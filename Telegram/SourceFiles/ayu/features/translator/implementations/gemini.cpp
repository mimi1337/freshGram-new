// This is the source code of freshGram.
#include "ayu/features/translator/implementations/gemini.h"

#include "ayu/ayu_settings.h"
#include "ayu/features/translator/html_parser.h"

#include <algorithm>
#include <memory>
#include <set>
#include <utility>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtCore/QJsonValue>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Ayu::Translator {
namespace {

constexpr auto kGeminiModelsUrl = "https://generativelanguage.googleapis.com/v1beta/models";
constexpr auto kGenerateTimeoutMs = 45000;
constexpr auto kModelsTimeoutMs = 15000;
constexpr auto kMaxModelsPages = 5;

[[nodiscard]] QString NormalizeModelId(QString model) {
	auto trimmed = model.trimmed();
	if (trimmed.startsWith(u"models/"_q)) {
		trimmed = trimmed.mid(7);
	}
	return trimmed;
}

[[nodiscard]] QString BuildSystemInstruction(
		const QString &customPrompt,
		const QString &toLang) {
	auto prompt = customPrompt.trimmed();
	if (prompt.isEmpty()) {
		prompt = GeminiTranslator::defaultSystemPrompt();
	}
	const auto target = toLang.trimmed();
	if (prompt.contains(u"{to}"_q) || prompt.contains(u"{lang}"_q)) {
		prompt.replace(u"{to}"_q, target);
		prompt.replace(u"{lang}"_q, target);
		return prompt;
	}
	return prompt + u"\nTarget language: "_q + target;
}

[[nodiscard]] QString ExtractErrorMessage(
		const QByteArray &body,
		not_null<QNetworkReply*> reply) {
	QJsonParseError parseError{};
	const auto doc = QJsonDocument::fromJson(body, &parseError);
	if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
		const auto errorObj = doc.object().value(u"error"_q).toObject();
		const auto message = errorObj.value(u"message"_q).toString().trimmed();
		if (!message.isEmpty()) {
			return message;
		}
	}
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	return (status > 0)
		? u"HTTP %1: %2"_q.arg(status).arg(reply->errorString())
		: reply->errorString();
}

[[nodiscard]] QString ExtractTranslatedText(const QByteArray &body) {
	QJsonParseError parseError{};
	const auto doc = QJsonDocument::fromJson(body, &parseError);
	if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
		return QString();
	}
	const auto candidates = doc.object().value(u"candidates"_q).toArray();
	if (candidates.isEmpty()) {
		return QString();
	}
	const auto content = candidates.at(0).toObject().value(u"content"_q).toObject();
	const auto parts = content.value(u"parts"_q).toArray();
	auto result = QString();
	for (const auto &partValue : parts) {
		if (!partValue.isObject()) {
			continue;
		}
		const auto partObj = partValue.toObject();
		// Skip model reasoning parts so only the translation reaches chat UI.
		if (partObj.value(u"thought"_q).toBool(false)) {
			continue;
		}
		result += partObj.value(u"text"_q).toString();
	}
	return result;
}

[[nodiscard]] bool SupportsGenerateContent(const QJsonObject &modelObj) {
	const auto methods = modelObj.value(u"supportedGenerationMethods"_q).toArray();
	for (const auto &method : methods) {
		if (method.toString() == u"generateContent"_q) {
			return true;
		}
	}
	return false;
}

} // namespace

GeminiTranslator &GeminiTranslator::instance() {
	static GeminiTranslator inst;
	return inst;
}

QString GeminiTranslator::defaultSystemPrompt() {
	return u"You are a precise translator. Translate the user's message into {to}. "
		"Preserve formatting, line breaks, names, links, and tone. "
		"Return only the translated text without explanations or quotes."_q;
}

GeminiTranslator::GeminiTranslator(QObject *parent)
: MultiThreadTranslator(parent) {
}

QPointer<QNetworkReply> GeminiTranslator::startSingleTranslation(
		const MultiThreadArgs &args) {
	const auto &text = args.parsedData.text;
	const auto &toLang = args.parsedData.toLang;
	const auto onSuccess = args.onSuccess;
	const auto onFail = args.onFail;

	const auto &settings = AyuSettings::getInstance();
	const auto apiKey = settings.geminiApiKey().trimmed();
	const auto modelId = NormalizeModelId(settings.geminiModel());

	if (text.empty()
		|| text.text.trimmed().isEmpty()
		|| toLang.trimmed().isEmpty()
		|| apiKey.isEmpty()
		|| modelId.isEmpty()) {
		if (onFail) {
			onFail();
		}
		return nullptr;
	}

	const auto url = QUrl(
		u"%1/%2:generateContent"_q.arg(
			QString::fromLatin1(kGeminiModelsUrl),
			QString::fromLatin1(QUrl::toPercentEncoding(modelId))));
	if (!url.isValid()) {
		if (onFail) {
			onFail();
		}
		return nullptr;
	}

	const auto instruction = BuildSystemInstruction(
		settings.geminiSystemPrompt(),
		toLang);

	QJsonObject root;
	QJsonArray contents;
	QJsonObject userContent;
	userContent.insert(u"role"_q, u"user"_q);
	QJsonArray userParts;
	QJsonObject userPart;

	// Gemma models reject systemInstruction on the Gemini REST API.
	if (modelId.contains(u"gemma"_q, Qt::CaseInsensitive)) {
		userPart.insert(u"text"_q, instruction + u"\n\n"_q + text.text);
	} else {
		QJsonObject systemObj;
		QJsonArray systemParts;
		QJsonObject systemPart;
		systemPart.insert(u"text"_q, instruction);
		systemParts.append(systemPart);
		systemObj.insert(u"parts"_q, systemParts);
		root.insert(u"systemInstruction"_q, systemObj);
		userPart.insert(u"text"_q, text.text);
	}

	userParts.append(userPart);
	userContent.insert(u"parts"_q, userParts);
	contents.append(userContent);
	root.insert(u"contents"_q, contents);

	const auto body = QJsonDocument(root).toJson(QJsonDocument::Compact);

	QNetworkRequest req(url);
	req.setHeader(QNetworkRequest::UserAgentHeader, randomDesktopUserAgent());
	req.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
	req.setRawHeader(QByteArrayLiteral("x-goog-api-key"), apiKey.toUtf8());

	QPointer<QNetworkReply> reply = _nam.post(req, body);

	auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(kGenerateTimeoutMs);
	QObject::connect(timer, &QTimer::timeout, reply, [reply] {
		if (!reply) {
			return;
		}
		if (reply->isRunning()) {
			reply->abort();
		}
	});
	timer->start();

	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		[reply, onSuccess, onFail, timer] {
			if (!reply) {
				return;
			}
			timer->stop();
			const auto guard = std::unique_ptr<QNetworkReply, void(*)(QNetworkReply *)>(
				reply,
				[](QNetworkReply *r) { r->deleteLater(); });
			const auto responseBody = reply->readAll();
			if (reply->error() != QNetworkReply::NoError) {
				LOG(("Gemini Translator: request failed: %1").arg(
					ExtractErrorMessage(responseBody, reply)));
				if (onFail) {
					onFail();
				}
				return;
			}
			const auto translated = ExtractTranslatedText(responseBody);
			if (translated.trimmed().isEmpty()) {
				if (onFail) {
					onFail();
				}
				return;
			}
			if (onSuccess) {
				onSuccess(shouldWrapInHtml()
					? Html::htmlToEntities(translated)
					: TextWithEntities{ .text = translated });
			}
		});

	return reply;
}

void GeminiTranslator::fetchAvailableModels(
		const QString &apiKey,
		QObject *context,
		std::function<void(std::vector<GeminiModelInfo>)> onSuccess,
		std::function<void(QString)> onFail) {
	const auto trimmedKey = apiKey.trimmed();
	if (trimmedKey.isEmpty()) {
		if (onFail) {
			onFail(u"API key is empty."_q);
		}
		return;
	}
	fetchModelsPage(
		trimmedKey,
		QString(),
		0,
		QPointer<QObject>(context),
		context != nullptr,
		{},
		std::move(onSuccess),
		std::move(onFail));
}

void GeminiTranslator::fetchModelsPage(
		const QString &apiKey,
		const QString &pageToken,
		int pageIndex,
		QPointer<QObject> guardContext,
		bool hasContext,
		std::vector<GeminiModelInfo> collected,
		std::function<void(std::vector<GeminiModelInfo>)> onSuccess,
		std::function<void(QString)> onFail) {
	if (hasContext && !guardContext) {
		return;
	}
	QUrl url(QString::fromLatin1(kGeminiModelsUrl));
	QUrlQuery query;
	query.addQueryItem(u"pageSize"_q, u"1000"_q);
	if (!pageToken.isEmpty()) {
		query.addQueryItem(u"pageToken"_q, pageToken);
	}
	url.setQuery(query);

	QNetworkRequest req(url);
	req.setHeader(QNetworkRequest::UserAgentHeader, randomDesktopUserAgent());
	req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
	req.setRawHeader(QByteArrayLiteral("x-goog-api-key"), apiKey.toUtf8());

	QPointer<QNetworkReply> reply = _nam.get(req);
	if (hasContext) {
		QObject::connect(
			guardContext.data(),
			&QObject::destroyed,
			reply,
			&QNetworkReply::abort);
	}

	auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(kModelsTimeoutMs);
	QObject::connect(timer, &QTimer::timeout, reply, [reply] {
		if (!reply) {
			return;
		}
		if (reply->isRunning()) {
			reply->abort();
		}
	});
	timer->start();

	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		[=,
			collected = std::move(collected),
			onSuccess = std::move(onSuccess),
			onFail = std::move(onFail)]() mutable {
			if (!reply) {
				return;
			}
			timer->stop();
			const auto guard = std::unique_ptr<QNetworkReply, void(*)(QNetworkReply *)>(
				reply,
				[](QNetworkReply *r) { r->deleteLater(); });
			if (hasContext && !guardContext) {
				return;
			}
			const auto responseBody = reply->readAll();
			if (reply->error() != QNetworkReply::NoError) {
				if (onFail) {
					onFail(ExtractErrorMessage(responseBody, reply));
				}
				return;
			}
			QJsonParseError parseError{};
			const auto doc = QJsonDocument::fromJson(responseBody, &parseError);
			if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
				if (onFail) {
					onFail(u"Invalid response from Gemini API."_q);
				}
				return;
			}
			const auto root = doc.object();
			const auto models = root.value(u"models"_q).toArray();
			for (const auto &entryValue : models) {
				if (!entryValue.isObject()) {
					continue;
				}
				const auto obj = entryValue.toObject();
				if (!SupportsGenerateContent(obj)) {
					continue;
				}
				const auto id = NormalizeModelId(obj.value(u"name"_q).toString());
				if (id.isEmpty()) {
					continue;
				}
				auto displayName = obj.value(u"displayName"_q).toString().trimmed();
				if (displayName.isEmpty()) {
					displayName = id;
				}
				collected.push_back(GeminiModelInfo{
					.id = id,
					.displayName = displayName,
				});
			}

			const auto nextToken = root.value(u"nextPageToken"_q).toString().trimmed();
			if (!nextToken.isEmpty() && (pageIndex + 1 < kMaxModelsPages)) {
				fetchModelsPage(
					apiKey,
					nextToken,
					pageIndex + 1,
					guardContext,
					hasContext,
					std::move(collected),
					std::move(onSuccess),
					std::move(onFail));
				return;
			}

			auto seen = std::set<QString>();
			auto unique = std::vector<GeminiModelInfo>();
			unique.reserve(collected.size());
			for (auto &item : collected) {
				if (seen.insert(item.id).second) {
					unique.push_back(std::move(item));
				}
			}
			std::sort(
				unique.begin(),
				unique.end(),
				[](const GeminiModelInfo &a, const GeminiModelInfo &b) {
					const auto aGemini = a.id.startsWith(u"gemini-"_q);
					const auto bGemini = b.id.startsWith(u"gemini-"_q);
					if (aGemini != bGemini) {
						return aGemini;
					}
					return aGemini ? (a.id > b.id) : (a.id < b.id);
				});
			if (onSuccess) {
				onSuccess(std::move(unique));
			}
		});
}

} // namespace Ayu::Translator
