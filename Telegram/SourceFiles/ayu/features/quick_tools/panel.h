// This file is part of freshGram.
#pragma once

#include "ayu/features/quick_tools/model.h"
#include <QtWidgets/QDialog>
#include <functional>

namespace FreshTools {

struct Actions {
	std::function<bool(const Data&)> save;
	std::function<bool(const QUrl&)> open;
	std::function<bool(const QByteArray&, const QString&)> applyFont;
};

enum class Tab { Browser, Profile, Font };

[[nodiscard]] QDialog *CreatePanel(
	QWidget *parent,
	Tab tab,
	Data initial,
	Actions actions);

} // namespace FreshTools
