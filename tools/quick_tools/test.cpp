// This file is part of freshGram.
#include "ayu/features/quick_tools/panel.h"
#include "lang_auto.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTabWidget>
#include <cassert>
#include <iostream>

using namespace FreshTools;

int main(int argc, char **argv) {
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication app(argc, argv);
	auto data = Data();
	const auto html = QByteArrayLiteral(
		"<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
		"<DT><A HREF=\"https://example.com/?a=1&amp;b=2\" ADD_DATE=\"1\" ICON=\"data:test\">A &amp; B</A>\n"
		"<dt><a href='https://example.com/?a=1&amp;b=2'>Duplicate</a>\n"
		"<DT><A HREF=\"javascript:alert(1)\">Bad</A>\n"
		"<DT><A HREF=\"file:///tmp/x\">Local</A>\n"
		"<DT><A HREF=\"https://user:password@example.org\">Private</A>\n"
		"<DT><A HREF=\"https://qt.io/\">Qt</A>\n");
	assert(ImportHtml(data, html) == 2);
	assert(data.links[0].title == QStringLiteral("A & B"));
	assert(data.links[0].url.query() == QStringLiteral("a=1&b=2"));
	assert(ImportHtml(data, html) == 0);
	assert(ImportHtml(data, QByteArray(kMaxHtml + 1, 'X')) == 0);
	assert(Decode(Encode(data))->links[1].url == data.links[1].url);
	assert(!Decode(QByteArrayLiteral("{}")));
	assert(!Decode(QByteArrayLiteral("{\"version\":1,\"links\":[[]]}")));
	assert(Alias(QStringLiteral(" @local_user ")) == QStringLiteral("local_user"));
	assert(Alias(QStringLiteral("name/other")).isEmpty());
	assert(Alias(QString(33, QChar(u'x'))).isEmpty());
	assert(Destination(QStringLiteral("example.org"), 0).host() == QStringLiteral("example.org"));
	assert(Destination(QStringLiteral("tg://resolve"), 1).isEmpty());
	assert(Destination(QStringLiteral("C++ & Qt"), 2).toEncoded()
		== QByteArrayLiteral("https://www.bing.com/search?q=C%2B%2B%20%26%20Qt"));
	assert(CleanLink(WebUrl(QStringLiteral("https://example.org/?utm_a=1&x=2&gclid=3#t")))
		.toEncoded() == QByteArrayLiteral("https://example.org/?x=2#t"));
	auto full = Data();
	auto many = QByteArray();
	for (auto i = 0; i < kMaxBookmarks + 10; ++i) {
		many += "<A HREF=\"https://example.org/" + QByteArray::number(i) + "\">X</A>\n";
	}
	assert(ImportHtml(full, many) == kMaxBookmarks);
	auto dir = QTemporaryDir();
	assert(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("test.html"));
	auto file = QFile(path);
	assert(file.open(QIODevice::WriteOnly));
	assert(file.write(html) == html.size());
	file.close();
	assert(ReadBounded(path, html.size()) == html);
	assert(ReadBounded(path, 10).isEmpty());
	assert(LoadFont(path).isEmpty());
	auto allow = true;
	auto opened = QUrl();
	auto saved = Data();
	auto font = QString();
	auto panel = CreatePanel(nullptr, Tab::Browser, {}, {
		.save = [&](const Data &next) {
			if (allow) saved = next;
			return allow;
		},
		.open = [&](const QUrl &url) { opened = url; return true; },
		.applyFont = [&](const QByteArray &bytes, const QString &name) {
			if (name.isEmpty()) {
				font.clear();
				return true;
			}
			const auto target = dir.filePath(QStringLiteral("font.ttf"));
			if (!SaveFont(target, bytes)) return false;
			font = LoadFont(target);
			return font == name;
		},
	});
	panel->show();
	app.processEvents();
	const auto push = [=](const QString &name) {
		for (const auto button : panel->findChildren<QPushButton*>()) {
			if (button->text() == name && button->isVisible()) {
				assert(button->isEnabled());
				button->click();
				return;
			}
		}
		assert(false);
	};
	const auto screenshot = [&](const QString &fileName) {
		app.processEvents();
		const auto dest = qEnvironmentVariable("QUICK_SCREENSHOTS");
		if (!dest.isEmpty()) assert(panel->grab().save(QDir(dest).filePath(fileName)));
	};
	const auto pick = [&](const QString &path) {
		app.processEvents();
		auto fileDialog = panel->findChild<QFileDialog*>();
		assert(fileDialog);
		fileDialog->fileSelected(path);
		fileDialog->reject();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	};
	auto list = panel->findChild<QListWidget*>();
	auto tabs = panel->findChild<QTabWidget*>();
	auto query = tabs->widget(0)->findChild<QLineEdit*>();
	assert(list && query);
	push(tr::fresh_QuickImport(tr::now));
	pick(path);
	assert(list->count() == 2 && saved.links.size() == 2 && opened.isEmpty());
	screenshot(QStringLiteral("browser.png"));
	query->setText(QStringLiteral("qt.io"));
	assert(list->count() == 1);
	list->setCurrentRow(0);
	list->itemActivated(list->currentItem());
	assert(opened.host() == QStringLiteral("qt.io"));
	allow = false;
	push(tr::fresh_QuickRemove(tr::now));
	assert(list->count() == 1);
	allow = true;
	push(tr::fresh_QuickRemove(tr::now));
	assert(list->count() == 0 && saved.links.size() == 1);
	query->setText(QStringLiteral("https://example.org/?x=1&utm_source=test"));
	push(tr::fresh_QuickClean(tr::now));
	assert(QApplication::clipboard()->text() == QStringLiteral("https://example.org/?x=1"));
	push(tr::fresh_QuickAdd(tr::now));
	assert(saved.links.size() == 2);
	query->setText(QStringLiteral("поиск"));
	query->returnPressed();
	assert(opened.host() == QStringLiteral("www.google.com"));
	tabs->setCurrentIndex(1);
	auto name = tabs->widget(1)->findChild<QLineEdit*>();
	name->setText(QStringLiteral("@sample"));
	panel->findChild<QCheckBox*>()->setChecked(true);
	push(tr::fresh_QuickSave(tr::now));
	assert(saved.alias == QStringLiteral("sample") && saved.badge);
	screenshot(QStringLiteral("profile.png"));
	name->setText(QStringLiteral("invalid name"));
	push(tr::fresh_QuickSave(tr::now));
	assert(saved.alias == QStringLiteral("sample"));
	name->clear();
	panel->findChild<QCheckBox*>()->setChecked(false);
	push(tr::fresh_QuickSave(tr::now));
	assert(saved.alias.isEmpty() && !saved.badge);
	tabs->setCurrentIndex(2);
	const auto ttf = qEnvironmentVariable("QUICK_TEST_FONT",
		QStringLiteral("/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf"));
	if (QFile::exists(ttf)) {
		push(tr::fresh_QuickChoose(tr::now));
		pick(ttf);
		screenshot(QStringLiteral("font.png"));
		push(tr::fresh_QuickApply(tr::now));
		assert(!font.isEmpty());
		push(tr::fresh_QuickReset(tr::now));
		assert(font.isEmpty());
		std::cout << "Font import, preview, reload and reset OK\n";
	} else {
		std::cout << "Font fixture missing, set QUICK_TEST_FONT to run font import.\n";
	}
	panel->close();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	std::cout << "Qt panel, bookmarks, profile and URL checks OK\n";
}
