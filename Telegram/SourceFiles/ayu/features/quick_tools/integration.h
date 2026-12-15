// This file is part of freshGram.
#pragma once

#include "ayu/features/quick_tools/panel.h"
#include "rpl/producer.h"

namespace Main {
class Session;
} // namespace Main

namespace FreshTools {

struct Profile {
	QString alias;
	bool badge = false;
};

void RegisterFont();
void Show(QWidget *parent, Main::Session &session, Tab tab = Tab::Browser);
[[nodiscard]] rpl::producer<Profile> ProfileValue(Main::Session &session);

} // namespace FreshTools
