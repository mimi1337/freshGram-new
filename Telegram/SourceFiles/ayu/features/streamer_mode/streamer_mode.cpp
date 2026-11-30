// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026

#include "ayu/features/streamer_mode/streamer_mode.h"

#include "ayu/ayu_settings.h"
#include "core/core_screenshot_protection.h"
#include "platform/platform_specific.h"
#include "rpl/combine.h"
#include "rpl/map.h"
#include "ui/effects/spoiler_mess.h"
#include "ui/text/text.h"
#include "ui/text/text_utilities.h"

#include <algorithm>
#include <QtGui/QImage>
#include <QtGui/QPainter>

namespace AyuFeatures::StreamerMode {

void init(Core::ScreenshotProtection &protection, rpl::lifetime &lifetime) {
	if (!Platform::ScreenshotProtectionSupported()) {
		return;
	}
	auto &settings = AyuSettings::getInstance();
	protection.addContentReason(
		rpl::combine(
			settings.streamerModeValue(),
			settings.streamerHideWholeWindowValue(),
			[](bool mode, bool hide) { return mode && hide; }),
		lifetime);
}

bool spoilersActive() {
	const auto &settings = AyuSettings::getInstance();
#ifdef Q_OS_LINUX
	return settings.streamerMode();
#else // Q_OS_LINUX
	return settings.streamerMode() && settings.streamerSpoilers();
#endif // Q_OS_LINUX
}

void refresh() {
	Ui::Text::SetNamesSpoilered(spoilersActive());
	Ui::SetSpoilersStatic(spoilersActive());
}

rpl::producer<bool> spoilersActiveValue() {
	auto &settings = AyuSettings::getInstance();
#ifdef Q_OS_LINUX
	return settings.streamerModeValue();
#else // Q_OS_LINUX
	return rpl::combine(
		settings.streamerModeValue(),
		settings.streamerSpoilersValue(),
		[](bool mode, bool spoilers) { return mode && spoilers; }
	) | rpl::distinct_until_changed();
#endif // Q_OS_LINUX
}

rpl::producer<TextWithEntities> spoilered(
		rpl::producer<TextWithEntities> text) {
	return rpl::combine(
		std::move(text),
		spoilersActiveValue()
	) | rpl::map([](TextWithEntities &&text, bool active) {
		const auto spoilered = std::any_of(
			text.entities.begin(),
			text.entities.end(),
			[](const EntityInText &entity) {
				return entity.type() == EntityType::Spoiler;
			});
		return (active && !text.empty() && !spoilered)
			? Ui::Text::Wrapped(std::move(text), EntityType::Spoiler)
			: std::move(text);
	});
}

void spoilerImage(QImage &image) {
	if (image.isNull()) {
		return;
	}
	constexpr auto kFormat = QImage::Format_ARGB32_Premultiplied;
	const auto size = image.size();
	const auto small = QSize(
		std::max(2, size.width() / 8),
		std::max(2, size.height() / 8));
	auto blurred = image.convertToFormat(kFormat).scaled(
		small,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation).scaled(
			size,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
	blurred.setDevicePixelRatio(image.devicePixelRatio());
	{
		auto p = QPainter(&blurred);
		p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
		p.drawImage(QRect(QPoint(), size / image.devicePixelRatio()), image);
		p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
		Ui::FillSpoilerRect(
			p,
			QRect(QPoint(), size / image.devicePixelRatio()),
			Ui::DefaultImageSpoiler().frame(0));
	}
	image = std::move(blurred);
}

} // namespace AyuFeatures::StreamerMode
