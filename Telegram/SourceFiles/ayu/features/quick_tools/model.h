// This file is part of freshGram.
#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <optional>

namespace FreshTools {

inline constexpr auto kMaxBookmarks = 3000;
inline constexpr auto kMaxHtml = 32 * 1024 * 1024;
inline constexpr auto kMaxFont = 24 * 1024 * 1024;

struct Bookmark {
	QString title;
	QUrl url;
};

struct Data {
	QList<Bookmark> links;
	QString alias;
	bool badge = false;
	int engine = 0;
};

[[nodiscard]] QUrl WebUrl(QString text);
[[nodiscard]] QUrl Destination(QString query, int engine);
[[nodiscard]] QUrl CleanLink(const QUrl &url);
[[nodiscard]] QString Alias(QString text);
[[nodiscard]] int ImportHtml(Data &data, const QByteArray &html);
[[nodiscard]] QByteArray Encode(const Data &data);
[[nodiscard]] std::optional<Data> Decode(const QByteArray &bytes);
[[nodiscard]] QByteArray ReadBounded(const QString &path, int limit);
[[nodiscard]] bool SaveFont(const QString &path, const QByteArray &bytes);
[[nodiscard]] QString LoadFont(const QString &path);

} // namespace FreshTools
