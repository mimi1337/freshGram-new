// SPDX-License-Identifier: GPL-3.0-or-later
#include "model.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <string_view>
#include <QtGui/QFontDatabase>
#include <QtGui/QRawFont>

#define FG(x) QStringLiteral(x)
namespace FreshTools {
namespace {
QString FontFile(const QString &root) {
	return root + FG("/display.sfnt");
}

bool WriteFile(const QString &path, const QByteArray &bytes) {
	if (path.isEmpty() || bytes.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
		return false;
	}
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly)) return false;
#ifndef Q_OS_WIN
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return false;
#endif
	return file.write(bytes) == bytes.size() && file.commit();
}

QString Decode(QString text) {
	// Only text entities used by Chromium exports. Never pass HTML to a browser,
	// rich-text view, JS engine or resource loader (including ICON attributes).
	return text.replace(FG("&quot;"), FG("\""))
		.replace(FG("&#39;"), FG("'"))
		.replace(FG("&apos;"), FG("'"))
		.replace(FG("&lt;"), FG("<"))
		.replace(FG("&gt;"), FG(">"))
		.replace(FG("&amp;"), FG("&"));
}

QString CleanTitle(QString title) {
	static const auto unsafe = QRegularExpression(FG("[\\p{Cc}\\p{Cf}]"));
	return title.remove(unsafe).simplified().left(120);
}
} // namespace

QString LocalRoot() {
	const auto local = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
	return local.isEmpty() ? QString() : local + FG("/fresh-tools-v1");
}

QString AccountFile(const Context &ctx) {
	if (!ctx.owner || ctx.root.isEmpty()) return {};
	const auto id = QCryptographicHash::hash(
		QByteArray::number(ctx.owner), QCryptographicHash::Sha256).toHex();
	return ctx.root + FG("/personal-") + QString::fromLatin1(id) + FG(".json");
}

QByteArray ReadFile(const QString &path, int limit) {
	if (path.isEmpty() || limit <= 0 || !QFileInfo(path).isFile()) return {};
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > limit) return {};
	const auto data = file.read(limit + 1);
	if (file.error() != QFileDevice::NoError || data.size() > limit) return {};
	return data;
}

QUrl SafeUrl(const QString &raw) {
	if (raw.size() > 2048 || raw.isEmpty() || raw.contains(QChar(92))) return {};
	static const auto bad = QRegularExpression(FG("[\\p{Cc}\\p{Cf}\\s]|%0[ad]|%00"),
		QRegularExpression::CaseInsensitiveOption);
	if (bad.match(raw).hasMatch()) return {};
	const QUrl url(raw, QUrl::StrictMode);
	if (!url.isValid() || (url.scheme() != FG("https") && url.scheme() != FG("http"))
			|| url.host().isEmpty() || url.authority().contains(QChar(64))
			|| url.toEncoded().size() > 2048) return {};
	// Skip links with common bearer credentials. Paths and arbitrary queries
	// can still be private; imported links stay on the device.
	static const auto sensitive = QRegularExpression(
		FG("(?:^|[?#&;])(?:access_token|id_token|refresh_token|session|sid|auth|token|password|api_key|apikey|secret|code)="),
		QRegularExpression::CaseInsensitiveOption);
	if (sensitive.match(QUrl::fromPercentEncoding(url.toEncoded())).hasMatch()) return {};
	return url;
}

QUrl SearchUrl(int engine, const QString &term) {
	const auto q = term.trimmed();
	if (q.isEmpty() || q.size() > 600 || engine < 0 || engine > 2) return {};
	const auto base = engine == 0 ? FG("https://www.google.com/search?q=")
		: engine == 1 ? FG("https://duckduckgo.com/?q=")
		: FG("https://ya.ru/search/?text=");
	return QUrl::fromEncoded(base.toLatin1() + QUrl::toPercentEncoding(q), QUrl::StrictMode);
}

QString CleanAlias(const QString &alias) {
	auto value = alias.trimmed();
	if (value.startsWith(QChar(64))) value.remove(0, 1);
	static const auto valid = QRegularExpression(FG("\\A[A-Za-z0-9_]{1,32}\\z"));
	return valid.match(value).hasMatch() ? value : QString();
}

Import ReadExport(const QByteArray &html, const QList<Bookmark> &existing) {
	Import result;
	if (html.size() > MaxHtml || !html.left(1024).toUpper().contains("NETSCAPE-BOOKMARK-FILE-1")) {
		return result;
	}
	auto seen = QSet<QByteArray>();
	for (const auto &entry : existing) seen.insert(entry.url.toEncoded());
	// Chrome, Brave and Edge all export one <DT><A HREF="..."> per line.
	// Work on views, NOT split(): large files of just '\n' must stay bounded.
	static const QRegularExpression link(
		FG("^\\s*<DT>\\s*<A\\s+HREF=\"([^\"<>]{1,2048})\"[^<>]*>([^<>]*)</A>\\s*$"),
		QRegularExpression::CaseInsensitiveOption);
	auto remaining = std::string_view(html.constData(), static_cast<size_t>(html.size()));
	while (!remaining.empty()) {
		const auto pos = remaining.find('\n');
		const auto line = remaining.substr(0, pos);
		remaining.remove_prefix(pos == std::string_view::npos ? remaining.size() : pos + 1);
		if (line.find("<A ") == std::string_view::npos
				&& line.find("<a ") == std::string_view::npos) continue;
		if (line.size() > 131072 || existing.size() + result.entries.size() >= MaxBookmarks) {
			++result.skipped;
			continue;
		}
		const auto text = QString::fromUtf8(line.data(), static_cast<int>(line.size()));
		const auto match = link.match(text);
		const auto url = match.hasMatch() ? SafeUrl(Decode(match.captured(1))) : QUrl();
		if (!url.isValid() || seen.contains(url.toEncoded())) {
			++result.skipped;
			continue;
		}
		seen.insert(url.toEncoded());
		const auto title = CleanTitle(Decode(match.captured(2)));
		result.entries.push_back({ title.isEmpty() ? url.host() : title, url });
	}
	return result;
}

State Load(const Context &ctx) {
	State result;
	const auto doc = QJsonDocument::fromJson(ReadFile(AccountFile(ctx), MaxHtml));
	const auto object = doc.object();
	if (object.value(FG("version")).toInt() != 1) return result;
	result.profile.alias = CleanAlias(object.value(FG("alias")).toString());
	result.profile.caption = object.value(FG("caption")).toBool() && !result.profile.alias.isEmpty();
	const auto items = object.value(FG("bookmarks")).toArray();
	QSet<QByteArray> seen;
	for (const auto &value : items) {
		if (result.entries.size() == MaxBookmarks) break;
		const auto entry = value.toObject();
		const auto url = SafeUrl(entry.value(FG("url")).toString());
		if (!url.isValid() || seen.contains(url.toEncoded())) continue;
		seen.insert(url.toEncoded());
		result.entries.push_back({ CleanTitle(entry.value(FG("title")).toString()), url });
	}
	return result;
}

bool Save(const Context &ctx, const State &state) {
	if (state.entries.size() > MaxBookmarks) return false;
	const auto alias = CleanAlias(state.profile.alias);
	if (alias != state.profile.alias || (state.profile.caption && alias.isEmpty())) return false;
	QJsonArray items;
	for (const auto &entry : state.entries) {
		if (!SafeUrl(entry.url.toString(QUrl::FullyEncoded)).isValid()) return false;
		items.push_back(QJsonObject{
			{ FG("title"), CleanTitle(entry.title) },
			{ FG("url"), entry.url.toString(QUrl::FullyEncoded) },
		});
	}
	const auto data = QJsonDocument(QJsonObject{
		{ FG("version"), 1 },
		{ FG("alias"), alias },
		{ FG("caption"), state.profile.caption },
		{ FG("bookmarks"), items },
	}).toJson(QJsonDocument::Compact);
	return data.size() <= MaxHtml && WriteFile(AccountFile(ctx), data);
}

QString PreviewFamily(const QByteArray &bytes) {
	if (bytes.size() < 32 || bytes.size() > MaxFont
			|| (!bytes.startsWith("OTTO") && !bytes.startsWith(QByteArray("\0\1\0\0", 4)))) {
		return {};
	}
	const QRawFont font(bytes, 16.);
	if (!font.isValid() || !font.supportsCharacter(QChar(65))) return {};
	return font.familyName();
}

bool SaveFont(const QByteArray &bytes, const QString &root) {
	return !root.isEmpty() && !PreviewFamily(bytes).isEmpty() && WriteFile(FontFile(root), bytes);
}

bool ResetFont(const QString &root) {
	return !root.isEmpty() && (!QFile::exists(FontFile(root)) || QFile::remove(FontFile(root)));
}

QString StartupFamily(const QString &fallback, const QString &root) {
	if (root.isEmpty() || qEnvironmentVariableIntValue("FRESHGRAM_SKIP_FONT") == 1) return fallback;
	const auto bytes = ReadFile(FontFile(root), MaxFont);
	if (PreviewFamily(bytes).isEmpty()) return fallback;
	const auto id = QFontDatabase::addApplicationFontFromData(bytes);
	if (id < 0) return fallback;
	const auto families = QFontDatabase::applicationFontFamilies(id);
	if (!families.isEmpty() && !families.front().isEmpty()) return families.front();
	QFontDatabase::removeApplicationFont(id);
	return fallback;
}
} // namespace FreshTools
#undef FG
