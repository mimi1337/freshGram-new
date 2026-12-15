// This file is part of freshGram.
#include "ayu/features/quick_tools/integration.h"

#include "ayu/data/fresh_vault.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang_auto.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "rpl/event_stream.h"
#include "rpl/filter.h"
#include "rpl/map.h"
#include "storage/localstorage.h"
#include "styles/style_widgets.h"
#include "ui/toast/toast.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtGui/QDesktopServices>

namespace FreshTools {
namespace {

QString FontPath() {
	return cWorkingDir() + u"tdata/quick_ui_font.ttf"_q;
}

QString DataPath(quint64 id) {
	return cWorkingDir() + u"tdata/quick_tools_%1.enc"_q.arg(id);
}

std::optional<Data> Read(quint64 id) {
	const auto path = DataPath(id);
	const auto info = QFileInfo(path);
	if (!info.exists()) {
		return Data();
	}
	if (info.size() > kMaxHtml) {
		return std::nullopt;
	}
	const auto bytes = FreshVault::ReadFile(path, true);
	return bytes ? Decode(*bytes) : std::nullopt;
}

struct Change {
	quint64 id;
	Profile profile;
};

rpl::event_stream<Change> &Changes() {
	static auto changes = rpl::event_stream<Change>();
	return changes;
}

bool ApplyFont(const QByteArray &bytes, const QString &family) {
	if (Core::App().passcodeLocked()) {
		return false;
	}
	const auto path = FontPath();
	if (family.isEmpty()) {
		if (QFile::exists(path) && !QFile::remove(path)) {
			return false;
		}
	} else if (!SaveFont(path, bytes)) {
		return false;
	}
	Core::App().settings().setCustomFontFamily(family);
	Local::writeSettings();
	Core::Restart();
	return true;
}

} // namespace

void RegisterFont() {
	// Register the file with Qt. The standard picker still owns the selection.
	(void)LoadFont(FontPath());
}

rpl::producer<Profile> ProfileValue(Main::Session &session) {
	const auto id = quint64(session.uniqueId());
	const auto data = Read(id);
	const auto initial = data ? Profile{ data->alias, data->badge } : Profile();
	return Changes().events_starting_with(Change{ id, initial })
		| rpl::filter([=](const Change &value) { return value.id == id; })
		| rpl::map([](const Change &value) { return value.profile; });
}

void Show(QWidget *parent, Main::Session &session, Tab tab) {
	static auto active = QPointer<QDialog>();
	if (Core::App().passcodeLocked()) {
		return;
	}
	if (active) {
		active->raise();
		active->activateWindow();
		return;
	}
	const auto id = quint64(session.uniqueId());
	auto data = Read(id);
	if (!data || !FreshVault::HasKey()) {
		Ui::Toast::Show(tr::fresh_QuickReadError(tr::now));
		return;
	}
	const auto panel = CreatePanel(parent, tab, std::move(*data), {
		.save = [=](const Data &updated) {
			if (Core::App().passcodeLocked()
				|| !FreshVault::WriteSealedFile(DataPath(id), Encode(updated))) {
				return false;
			}
			Changes().fire(Change{ id, { updated.alias, updated.badge } });
			return true;
		},
		.open = [](const QUrl &url) {
			return !Core::App().passcodeLocked() && QDesktopServices::openUrl(url);
		},
		.applyFont = &ApplyFont,
	});
	active = panel;
	auto palette = panel->palette();
	palette.setColor(QPalette::Window, st::windowBg->c);
	palette.setColor(QPalette::Base, st::windowBg->c);
	palette.setColor(QPalette::Button, st::windowBgOver->c);
	palette.setColor(QPalette::Text, st::windowFg->c);
	palette.setColor(QPalette::WindowText, st::windowFg->c);
	palette.setColor(QPalette::ButtonText, st::windowFg->c);
	palette.setColor(QPalette::Highlight, st::windowActiveTextFg->c);
	palette.setColor(QPalette::HighlightedText, st::windowBg->c);
	panel->setPalette(palette);
	panel->setFont(st::normalFont);
	const auto life = std::make_shared<rpl::lifetime>();
	QObject::connect(panel, &QObject::destroyed, [life] { life->destroy(); });
	Core::App().passcodeLockChanges() | rpl::on_next([=](bool locked) {
		if (locked) {
			panel->reject();
		}
	}, *life);
	session.account().sessionChanges() | rpl::on_next([=] {
		panel->reject();
	}, *life);
	Core::App().domain().activeSessionChanges() | rpl::on_next([=] {
		panel->reject();
	}, *life);
	panel->open();
}

} // namespace FreshTools
