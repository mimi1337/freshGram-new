/*
This file is part of freshGram. The compose stash is ported from Forkgram
(https://github.com/forkgram/tdesktop), based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "ayu/features/compose_stash/compose_stash_storage.h"

#include "ayu/data/ayu_database.h"
#include "ayu/data/messages_storage.h"
#include "ayu/features/compose_stash/compose_stash.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/unixtime.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "ui/text/text_entity.h"

#include "styles/style_boxes.h"

#include <QtCore/QBuffer>
#include <QtCore/QDataStream>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>

namespace FreshComposeStash {
namespace {

constexpr auto kPreviousVersion = qint32(1);
constexpr auto kVersion = qint32(2);

using Image = Ui::PreparedFileInformation::Image;
using Video = Ui::PreparedFileInformation::Video;

struct Ids {
	ID userId = 0;
	ID dialogId = 0;
	ID topicRootId = 0;
	ID monoforumPeerId = 0;
};

[[nodiscard]] Ids IdsFor(not_null<History*> history, Data::DraftKey key) {
	return {
		.userId = AyuMessages::storageUserId(history->peer),
		.dialogId = getDialogIdFromPeer(history->peer),
		.topicRootId = ID(key.topicRootId().bare),
		.monoforumPeerId = ID(key.monoforumPeerId().value),
	};
}

[[nodiscard]] bool Storable(const Data::ComposeStash &stash) {
	const auto &draft = stash.draft;
	return !draft.hasRichMessage()
		&& (!draft.textWithTags.text.isEmpty()
			|| draft.reply.replying()
			|| draft.suggest.exists
			|| !stash.forward.ids.empty()
			|| stash.hasFiles());
}

void WritePhotoEdits(
		QDataStream &stream,
		const Editor::PhotoModifications &edits) {
	stream << qint32(edits.angle) << edits.flipped << edits.crop
		<< qint32(edits.cropType) << qint32(edits.cropMode)
		<< qint32(edits.cornersLevel);
}

void ReadPhotoEdits(QDataStream &stream, Editor::PhotoModifications &edits) {
	auto angle = qint32();
	auto type = qint32();
	auto mode = qint32();
	auto corners = qint32();
	stream >> angle >> edits.flipped >> edits.crop >> type >> mode >> corners;
	if (type < 0 || type > qint32(Editor::EditorData::CropType::RoundedRect)
		|| mode < 0 || mode > qint32(Editor::EditorData::CropMode::Mask)
		|| corners < 0 || corners > qint32(Editor::RoundedCornersLevel::None)) {
		stream.setStatus(QDataStream::ReadCorruptData);
		return;
	}
	edits.angle = angle;
	edits.cropType = Editor::EditorData::CropType(type);
	edits.cropMode = Editor::EditorData::CropMode(mode);
	edits.cornersLevel = Editor::RoundedCornersLevel(corners);
}

void WriteAnimation(QDataStream &stream, const Media::Encode::Job *job) {
	using namespace Media::Encode;
	const auto source = job ? std::get_if<StillSource>(&job->source) : nullptr;
	stream << bool(source);
	if (!source) {
		return;
	}
	stream << source->base << qint64(source->duration) << source->fps
		<< qint32(job->bitrate) << job->silentLoop;
	stream << qint32(job->overlay.size());
	for (const auto &layer : job->overlay) {
		const auto image = std::get_if<QImage>(&layer);
		stream << bool(image);
		if (image) {
			stream << *image;
		} else {
			const auto &entity = std::get<AnimatedEntity>(layer);
			stream << qint32(entity.kind) << entity.bytes << entity.geometry
				<< entity.rotation << entity.flipped;
		}
	}
	stream << qint32(job->attachedStickerIds.size());
	for (const auto id : job->attachedStickerIds) {
		stream << quint64(id);
	}
}

[[nodiscard]] std::shared_ptr<Media::Encode::Job> ReadAnimation(
		QDataStream &stream) {
	using namespace Media::Encode;
	auto present = false;
	stream >> present;
	if (!present) {
		return nullptr;
	}
	auto result = std::make_shared<Job>();
	auto &source = result->source.emplace<StillSource>();
	auto duration = qint64();
	auto bitrate = qint32();
	auto count = qint32();
	stream >> source.base >> duration >> source.fps >> bitrate
		>> result->silentLoop >> count;
	source.duration = duration;
	result->bitrate = bitrate;

	const auto validCount = [&](qint32 count, int minimumBytes) {
		return stream.status() == QDataStream::Ok
			&& count >= 0
			&& count <= stream.device()->bytesAvailable() / minimumBytes;
	};
	if (!validCount(count, 1)) {
		stream.setStatus(QDataStream::ReadCorruptData);
		return nullptr;
	}
	for (auto i = 0; i != count; ++i) {
		auto image = false;
		stream >> image;
		if (image) {
			auto layer = QImage();
			stream >> layer;
			result->overlay.emplace_back(std::move(layer));
		} else {
			auto entity = AnimatedEntity();
			auto kind = qint32();
			stream >> kind >> entity.bytes >> entity.geometry
				>> entity.rotation >> entity.flipped;
			if (kind < 0 || kind > qint32(AnimatedEntity::Kind::Webm)) {
				stream.setStatus(QDataStream::ReadCorruptData);
				return nullptr;
			}
			entity.kind = AnimatedEntity::Kind(kind);
			result->overlay.emplace_back(std::move(entity));
		}
	}
	stream >> count;
	if (!validCount(count, sizeof(quint64))) {
		stream.setStatus(QDataStream::ReadCorruptData);
		return nullptr;
	}
	for (auto i = 0; i != count; ++i) {
		auto id = quint64();
		stream >> id;
		result->attachedStickerIds.push_back(id);
	}
	return result;
}

void WriteFile(
		QDataStream &stream,
		const Ui::PreparedFile &file,
		bool allowCover) {
	const auto image = file.information
		? std::get_if<Image>(&file.information->media)
		: nullptr;
	const auto video = file.information
		? std::get_if<Video>(&file.information->media)
		: nullptr;
	auto path = file.path.isEmpty()
		? QString()
		: QFileInfo(file.path).absoluteFilePath();
	auto content = file.content;
	auto pixels = QImage();
	auto animation = file.animationJob;
	auto photoEdits = Editor::PhotoModifications();
	if (image && image->modifications.paint) {
		auto snapshot = Ui::PreparedList();
		auto &copy = snapshot.files.emplace_back(file.path);
		copy.content = file.content;
		copy.sendLargePhotos = file.sendLargePhotos;
		copy.information = std::make_unique<Ui::PreparedFileInformation>(
			*file.information);
		Storage::ApplyModifications(snapshot, true);
		pixels = std::get<Image>(copy.information->media).data;
		animation = std::move(copy.animationJob);
		path.clear();
		content.clear();
	} else if (image) {
		photoEdits = image->modifications;
		if (path.isEmpty() && content.isEmpty()) {
			pixels = image->data;
		}
	}
	stream << path << file.displayName << file.caption.text
		<< TextUtilities::SerializeTags(file.caption.tags)
		<< content << pixels << qint64(file.size) << qint64(file.ttlSeconds)
		<< file.spoiler << file.sendLargePhotos;
	stream << bool(file.archive);
	if (const auto archive = file.archive.get()) {
		stream << archive->folder << archive->root << archive->paths;
	}
	WritePhotoEdits(stream, photoEdits);
	stream << bool(video);
	if (video) {
		const auto &edits = video->modifications;
		WritePhotoEdits(stream, edits.geometry);
		stream << qint64(edits.from) << qint64(edits.till)
			<< qint64(edits.cover) << qint32(edits.quality) << edits.gif
			<< video->thumbnail;
	}
	WriteAnimation(stream, animation.get());
	const auto cover = allowCover ? file.videoCover.get() : nullptr;
	stream << bool(cover);
	if (cover) {
		WriteFile(stream, *cover, false);
	}
}

[[nodiscard]] Ui::PreparedFile ReadFile(
		QDataStream &stream,
		Ui::PreparedList &list,
		bool allowCover) {
	auto file = Ui::PreparedFile(QString());
	auto tags = QByteArray();
	auto pixels = QImage();
	auto size = qint64();
	auto ttl = qint64();
	stream >> file.path >> file.displayName >> file.caption.text >> tags
		>> file.content >> pixels >> size >> ttl >> file.spoiler
		>> file.sendLargePhotos;
	file.caption.tags = TextUtilities::DeserializeTags(
		tags,
		int(file.caption.text.size()));
	file.size = size;
	file.ttlSeconds = ttl;
	auto archive = false;
	stream >> archive;
	if (archive) {
		file.archive = std::make_shared<Ui::PreparedFileArchive>();
		stream >> file.archive->folder >> file.archive->root
			>> file.archive->paths;
	}
	auto photoEdits = Editor::PhotoModifications();
	ReadPhotoEdits(stream, photoEdits);
	auto video = false;
	stream >> video;
	auto videoEdits = Editor::VideoModifications();
	auto coverFrame = QImage();
	if (video) {
		auto from = qint64();
		auto till = qint64();
		auto cover = qint64();
		auto quality = qint32();
		ReadPhotoEdits(stream, videoEdits.geometry);
		stream >> from >> till >> cover >> quality >> videoEdits.gif
			>> coverFrame;
		videoEdits.from = from;
		videoEdits.till = till;
		videoEdits.cover = cover;
		videoEdits.quality = quality;
	}
	file.animationJob = ReadAnimation(stream);
	auto hasCover = false;
	stream >> hasCover;
	if (hasCover && allowCover && stream.status() == QDataStream::Ok) {
		file.videoCover = std::make_unique<Ui::PreparedFile>(
			ReadFile(stream, list, false));
	} else if (hasCover) {
		stream.setStatus(QDataStream::ReadCorruptData);
	}
	if (stream.status() != QDataStream::Ok) {
		return file;
	}

	const auto info = QFileInfo(file.path);
	if (file.archive || (!file.path.isEmpty()
		&& (!info.isFile() || !info.isReadable() || !info.size()))) {
		file.information = std::make_unique<Ui::PreparedFileInformation>();
		if (file.archive) {
			file.information->filemime = u"application/zip"_q;
		} else {
			list.error = Ui::PreparedList::Error::EmptyFile;
			list.errorData = file.path;
		}
		return file;
	}
	if (!pixels.isNull()) {
		file.information = std::make_unique<Ui::PreparedFileInformation>();
		FileLoadTask::FillImageInformation(
			std::move(pixels),
			false,
			file.information);
	} else if (file.path.isEmpty() && file.content.isEmpty()) {
		stream.setStatus(QDataStream::ReadCorruptData);
		return file;
	}
	const auto previewWidth = st::sendMediaPreviewSize;
	const auto sideLimit = PhotoSideLimit(file.sendLargePhotos);
	Storage::PrepareDetails(file, previewWidth, sideLimit);
	if (const auto image = std::get_if<Image>(&file.information->media)) {
		image->modifications = std::move(photoEdits);
		if (image->modifications) {
			Storage::UpdateImageDetails(file, previewWidth, sideLimit);
		}
	} else if (video) {
		if (const auto data = std::get_if<Video>(&file.information->media)) {
			data->modifications = std::move(videoEdits);
			if (!coverFrame.isNull()) {
				data->thumbnail = std::move(coverFrame);
			}
			Storage::UpdateVideoDetails(file, previewWidth, sideLimit);
		}
	}
	return file;
}

void WriteFiles(QDataStream &stream, const Ui::PreparedList &list) {
	const auto mode = list.overrideSendImagesAsPhotos;
	stream << qint8(mode ? int(*mode) : -1);
	stream << qint32(list.files.size() + list.filesToProcess.size());
	for (const auto &file : list.files) {
		WriteFile(stream, file, true);
	}
	for (const auto &file : list.filesToProcess) {
		WriteFile(stream, file, true);
	}
}

void ReadFiles(QDataStream &stream, Ui::PreparedList &list) {
	auto mode = qint8();
	auto count = qint32();
	stream >> mode >> count;
	if (mode < -1 || mode > 1
		|| count < 0 || count > stream.device()->bytesAvailable()) {
		stream.setStatus(QDataStream::ReadCorruptData);
		return;
	}
	if (mode >= 0) {
		list.overrideSendImagesAsPhotos = bool(mode);
	}
	for (auto i = 0; i != count && stream.status() == QDataStream::Ok; ++i) {
		list.files.push_back(ReadFile(stream, list, true));
	}
}

[[nodiscard]] std::vector<char> Pack(const Data::ComposeStash &stash) {
	auto bytes = QByteArray();
	auto buffer = QBuffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	auto stream = QDataStream(&buffer);
	stream.setVersion(QDataStream::Qt_5_1);

	const auto &draft = stash.draft;
	stream << kVersion << draft.textWithTags.text;
	stream << qint32(draft.textWithTags.tags.size());
	for (const auto &tag : draft.textWithTags.tags) {
		stream << qint32(tag.offset) << qint32(tag.length) << tag.id;
	}
	const auto &reply = draft.reply;
	stream << quint64(reply.messageId.peer.value)
		<< qint64(reply.messageId.msg.bare)
		<< reply.quote.text
		<< qint32(reply.quoteOffset)
		<< qint64(reply.topicRootId.bare)
		<< quint64(reply.monoforumPeerId.value);
	const auto &suggest = draft.suggest;
	stream << quint32(suggest.exists)
		<< quint32(suggest.priceWhole)
		<< quint32(suggest.priceNano)
		<< quint32(suggest.ton)
		<< qint32(suggest.date)
		<< qint32(suggest.offerDuration);
	stream << qint32(draft.cursor.position)
		<< qint32(draft.cursor.anchor)
		<< qint32(draft.cursor.scroll);
	stream << qint32(stash.forward.ids.size());
	for (const auto &id : stash.forward.ids) {
		stream << quint64(id.peer.value) << qint64(id.msg.bare);
	}
	stream << qint32(stash.forward.options);
	const auto &webpage = draft.webpage;
	stream << quint64(webpage.id) << webpage.url
		<< bool(webpage.forceLargeMedia) << bool(webpage.forceSmallMedia)
		<< bool(webpage.invert) << bool(webpage.manual) << bool(webpage.removed)
		<< bool(webpage.previewChanged);
	WriteFiles(stream, stash.files);
	if (stream.status() != QDataStream::Ok) {
		return {};
	}
	return std::vector<char>(bytes.constData(), bytes.constData() + bytes.size());
}

[[nodiscard]] std::unique_ptr<Data::ComposeStash> Unpack(
		const std::vector<char> &payload) {
	auto bytes = QByteArray(payload.data(), qsizetype(payload.size()));
	auto stream = QDataStream(&bytes, QIODevice::ReadOnly);
	stream.setVersion(QDataStream::Qt_5_1);

	auto version = qint32();
	auto text = QString();
	auto count = qint32();
	stream >> version >> text >> count;
	if (stream.status() != QDataStream::Ok
		|| (version != kVersion && version != kPreviousVersion)
		|| count < 0
		|| count > text.size()) {
		return nullptr;
	}
	auto with = TextWithTags();
	with.text = text;
	for (auto i = 0; i != count; ++i) {
		auto offset = qint32();
		auto length = qint32();
		auto id = QString();
		stream >> offset >> length >> id;
		with.tags.push_back({ offset, length, id });
	}
	auto reply = FullReplyTo();
	auto peer = quint64();
	auto msg = qint64();
	auto quote = QString();
	auto quoteOffset = qint32();
	auto topicRootId = qint64();
	auto monoforum = quint64();
	stream >> peer >> msg >> quote >> quoteOffset >> topicRootId >> monoforum;
	reply.messageId = FullMsgId(PeerId(peer), MsgId(msg));
	reply.quote.text = quote;
	reply.quoteOffset = quoteOffset;
	reply.topicRootId = MsgId(topicRootId);
	reply.monoforumPeerId = PeerId(monoforum);

	auto suggest = SuggestOptions();
	auto exists = quint32();
	auto whole = quint32();
	auto nano = quint32();
	auto ton = quint32();
	auto date = qint32();
	auto duration = qint32();
	stream >> exists >> whole >> nano >> ton >> date >> duration;
	suggest.exists = exists;
	suggest.priceWhole = whole;
	suggest.priceNano = nano;
	suggest.ton = ton;
	suggest.date = date;
	suggest.offerDuration = duration;

	auto position = qint32();
	auto anchor = qint32();
	auto scroll = qint32();
	stream >> position >> anchor >> scroll;

	auto forward = Data::ForwardDraft();
	auto ids = qint32();
	stream >> ids;
	if (stream.status() != QDataStream::Ok || ids < 0 || ids > 100000) {
		return nullptr;
	}
	for (auto i = 0; i != ids; ++i) {
		auto idPeer = quint64();
		auto idMsg = qint64();
		stream >> idPeer >> idMsg;
		forward.ids.push_back(FullMsgId(PeerId(idPeer), MsgId(idMsg)));
	}
	auto options = qint32();
	stream >> options;
	if (stream.status() != QDataStream::Ok) {
		return nullptr;
	}
	forward.options = Data::ForwardOptions(options);

	auto result = std::make_unique<Data::ComposeStash>();
	auto webpage = Data::WebPageDraft();
	if (version >= kVersion) {
		auto id = quint64();
		auto large = false;
		auto small = false;
		auto invert = false;
		auto manual = false;
		auto removed = false;
		auto changed = false;
		stream >> id >> webpage.url >> large >> small >> invert >> manual
			>> removed >> changed;
		webpage.id = id;
		webpage.forceLargeMedia = large;
		webpage.forceSmallMedia = small;
		webpage.invert = invert;
		webpage.manual = manual;
		webpage.removed = removed;
		webpage.previewChanged = changed;
		ReadFiles(stream, result->files);
		if (stream.status() != QDataStream::Ok) {
			return nullptr;
		}
	}
	result->draft = Data::Draft(
		with,
		reply,
		suggest,
		MessageCursor(position, anchor, scroll),
		std::move(webpage));
	result->forward = std::move(forward);
	return result;
}

} // namespace

void Persist(
		not_null<History*> history,
		Data::DraftKey key,
		const Data::ComposeStash *stash) {
	const auto ids = IdsFor(history, key);
	if (!stash || !Storable(*stash)) {
		AyuDatabase::removeComposeStash(
			ids.userId,
			ids.dialogId,
			ids.topicRootId,
			ids.monoforumPeerId);
		return;
	}
	auto payload = Pack(*stash);
	if (payload.empty()) {
		return;
	}
	AyuDatabase::saveComposeStash({
		0,
		ids.userId,
		ids.dialogId,
		ids.topicRootId,
		ids.monoforumPeerId,
		std::move(payload),
		base::unixtime::now(),
	});
}

std::unique_ptr<Data::ComposeStash> Restore(
		not_null<History*> history,
		Data::DraftKey key) {
	const auto ids = IdsFor(history, key);
	const auto row = AyuDatabase::getComposeStash(
		ids.userId,
		ids.dialogId,
		ids.topicRootId,
		ids.monoforumPeerId);
	return row ? Unpack(row->payload) : nullptr;
}

} // namespace FreshComposeStash
