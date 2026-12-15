// This file is part of freshGram.
#include "ayu/features/quick_tools/model.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QUrlQuery>
#include <QtGui/QFontDatabase>

namespace FreshTools {
namespace {

QString Unescape(QString s) {
	return s.replace(QStringLiteral("&quot;"), QStringLiteral("\""))
		.replace(QStringLiteral("&#39;"), QStringLiteral("'"))
		.replace(QStringLiteral("&#x27;"), QStringLiteral("'"))
		.replace(QStringLiteral("&lt;"), QStringLiteral("<"))
		.replace(QStringLiteral("&gt;"), QStringLiteral(">"))
		.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
}

QString Title(QString s, const QUrl &url) {
	static const auto controls = QRegularExpression(
		QStringLiteral("[\\p{Cc}\\p{Cf}]"));
	s = s.left(160).remove(controls).simplified();
	return s.isEmpty() ? url.host() : s;
}

} // namespace

QUrl WebUrl(QString text) {
	text = text.trimmed();
	if (text.isEmpty() || text.size() > 4096 || text.contains(QChar(u'\\'))) {
		return {};
	}
	const auto url = QUrl(text, QUrl::StrictMode);
	return (url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
		&& url.toEncoded().size() <= 4096
		&& (url.scheme() == QStringLiteral("https")
			|| url.scheme() == QStringLiteral("http")))
		? url
		: QUrl();
}

QUrl Destination(QString query, int engine) {
	query = query.trimmed();
	if (query.isEmpty() || query.size() > 4096) {
		return {};
	}
	if (const auto direct = WebUrl(query); !direct.isEmpty()) {
		return direct;
	}
	static const auto scheme = QRegularExpression(
		QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]*:"));
	if (scheme.match(query).hasMatch()) {
		return {};
	}
	if (query.contains(QChar(u'.')) && !query.contains(QChar(u'@'))) {
		const auto site = WebUrl(QStringLiteral("https://") + query);
		if (site.host().contains(QChar(u'.'))) {
			return site;
		}
	}
	const auto base = (engine == 1)
		? QByteArrayLiteral("https://duckduckgo.com/?q=")
		: (engine == 2)
		? QByteArrayLiteral("https://www.bing.com/search?q=")
		: QByteArrayLiteral("https://www.google.com/search?q=");
	return QUrl::fromEncoded(base + QUrl::toPercentEncoding(query));
}

QUrl CleanLink(const QUrl &url) {
	auto result = url;
	auto query = QUrlQuery(url);
	for (const auto &pair : query.queryItems()) {
		const auto key = pair.first.toLower();
		if (key.startsWith(QStringLiteral("utm_"))
			|| key == QStringLiteral("fbclid")
			|| key == QStringLiteral("gclid")
			|| key == QStringLiteral("msclkid")) {
			query.removeAllQueryItems(pair.first);
		}
	}
	result.setQuery(query);
	return result;
}

QString Alias(QString text) {
	text = text.trimmed();
	if (text.startsWith(QChar(u'@'))) {
		text.remove(0, 1);
	}
	static const auto valid = QRegularExpression(
		QStringLiteral("^[A-Za-z0-9_]{1,32}$"));
	return valid.match(text).hasMatch() ? text : QString();
}

int ImportHtml(Data &data, const QByteArray &html) {
	if (html.isEmpty() || html.size() > kMaxHtml) {
		return 0;
	}
	// Chromium bookmark exports put one anchor per line. Never render the
	// supplied HTML or resolve its icons, scripts or external resources.
	static const auto anchor = QRegularExpression(
		QStringLiteral(R"re(<a\s+href\s*=\s*["']([^"']{1,4096})["'][^>]*>([^<]*)</a>)re"),
		QRegularExpression::CaseInsensitiveOption);
	auto seen = QSet<QUrl>();
	for (const auto &item : data.links) {
		seen.insert(item.url);
	}
	const auto before = data.links.size();
	auto matches = anchor.globalMatch(QString::fromUtf8(html));
	while (matches.hasNext() && data.links.size() < kMaxBookmarks) {
		const auto match = matches.next();
		const auto url = WebUrl(Unescape(match.captured(1)));
		if (!url.isEmpty() && !seen.contains(url)) {
			seen.insert(url);
			data.links.push_back({ Title(Unescape(match.captured(2)), url), url });
		}
	}
	return int(data.links.size() - before);
}

QByteArray Encode(const Data &data) {
	auto links = QJsonArray();
	for (const auto &link : data.links) {
		links.append(QJsonArray{ link.title, link.url.toString(QUrl::FullyEncoded) });
	}
	return QJsonDocument(QJsonObject{
		{ QStringLiteral("version"), 1 },
		{ QStringLiteral("alias"), data.alias },
		{ QStringLiteral("badge"), data.badge },
		{ QStringLiteral("engine"), data.engine },
		{ QStringLiteral("links"), links },
	}).toJson(QJsonDocument::Compact);
}

std::optional<Data> Decode(const QByteArray &bytes) {
	const auto obj = QJsonDocument::fromJson(bytes).object();
	const auto links = obj.value(QStringLiteral("links"));
	if (obj.value(QStringLiteral("version")).toInt() != 1
		|| !links.isArray() || links.toArray().size() > kMaxBookmarks) {
		return std::nullopt;
	}
	auto data = Data();
	data.alias = Alias(obj.value(QStringLiteral("alias")).toString());
	data.badge = obj.value(QStringLiteral("badge")).toBool();
	data.engine = obj.value(QStringLiteral("engine")).toInt();
	if (data.engine < 0 || data.engine > 2) {
		data.engine = 0;
	}
	for (const auto &entry : links.toArray()) {
		const auto pair = entry.toArray();
		if (pair.size() != 2 || !pair.at(0).isString()) {
			return std::nullopt;
		}
		const auto url = WebUrl(pair.at(1).toString());
		if (url.isEmpty()) {
			return std::nullopt;
		}
		data.links.push_back({ Title(pair.at(0).toString(), url), url });
	}
	return data;
}

QByteArray ReadBounded(const QString &path, int limit) {
	auto file = QFile(path);
	if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)
		|| file.size() > limit) {
		return {};
	}
	const auto bytes = file.read(limit + 1);
	return (file.error() == QFileDevice::NoError && bytes.size() <= limit)
		? bytes
		: QByteArray();
}

bool SaveFont(const QString &path, const QByteArray &bytes) {
	auto file = QSaveFile(path);
	return !bytes.isEmpty() && bytes.size() <= kMaxFont
		&& file.open(QIODevice::WriteOnly)
		&& file.write(bytes) == bytes.size()
		&& file.commit();
}

QString LoadFont(const QString &path) {
	const auto info = QFileInfo(path);
	if (!info.isFile() || info.size() > kMaxFont) {
		return {};
	}
	const auto id = QFontDatabase::addApplicationFont(path);
	return (id < 0) ? QString() : QFontDatabase::applicationFontFamilies(id).value(0);
}

} // namespace FreshTools
