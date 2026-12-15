// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtGui/QColor>
#include <functional>

class QWidget;

namespace FreshTools {

struct Context {
	QString root;
	quint64 owner = 0;
	// Tests inject an offline sink. Production uses the system browser.
	std::function<bool(const QUrl &)> open = {};
};

[[nodiscard]] QString LocalRoot();
[[nodiscard]] QString StartupFamily(const QString &fallback, const QString &root);
[[nodiscard]] bool ResetFont(const QString &root);
[[nodiscard]] QWidget *MakeGlobe(
	QWidget *parent, Context ctx, std::function<QColor(bool)> color);
[[nodiscard]] bool RoomForGlobe(int fieldWidth, int buttonWidth, bool fieldShown);
// Caller must be displaying its own normal user profile, not saved messages,
// a topic, a sublist, or another account. No Telegram object enters this module.
[[nodiscard]] QWidget *MakeSelfPreview(
	QWidget *parent, const Context &ctx, bool ownProfile);
void ShowPanel(QWidget *parent, const Context &ctx);

} // namespace FreshTools
