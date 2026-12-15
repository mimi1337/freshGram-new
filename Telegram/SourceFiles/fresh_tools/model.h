// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fresh_tools.h"
#include <QtCore/QList>
#include <QtCore/QByteArray>
#include <QtCore/QSet>

namespace FreshTools {

inline constexpr int MaxBookmarks = 1500;
inline constexpr int MaxHtml = 8 * 1024 * 1024;
inline constexpr int MaxFont = 12 * 1024 * 1024;

struct Bookmark {
	QString title;
	QUrl url;
};
struct Import {
	QList<Bookmark> entries;
	int skipped = 0;
};
struct Profile {
	QString alias;
	bool caption = false;
};
struct State {
	Profile profile;
	QList<Bookmark> entries;
};

[[nodiscard]] QString AccountFile(const Context &ctx);
[[nodiscard]] State Load(const Context &ctx);
[[nodiscard]] bool Save(const Context &ctx, const State &state);
[[nodiscard]] QByteArray ReadFile(const QString &path, int limit);
[[nodiscard]] QUrl SafeUrl(const QString &raw);
[[nodiscard]] QUrl SearchUrl(int engine, const QString &term);
[[nodiscard]] Import ReadExport(const QByteArray &html, const QList<Bookmark> &existing);
[[nodiscard]] QString CleanAlias(const QString &alias);
[[nodiscard]] QString PreviewFamily(const QByteArray &bytes);
[[nodiscard]] bool SaveFont(const QByteArray &bytes, const QString &root);

} // namespace FreshTools
