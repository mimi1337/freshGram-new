// SPDX-License-Identifier: GPL-3.0-or-later
#include "model.h"
#include <QtCore/QTemporaryDir>
#include <QtCore/QFile>
#include <QtGui/QClipboard>
#include <QtTest/QTest>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QTabBar>
#include <cstdio>

using namespace FreshTools;
#define FG(x) QStringLiteral(x)
static int count = 0;
#define CHECK(e) do { if (!(e)) { std::fprintf(stderr, "FAILED at line %d: %s\n", __LINE__, #e); std::exit(2); } ++count; } while(false)

void events() {
	QApplication::processEvents();
	QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QApplication::processEvents();
}

template <class T> T *get(QWidget *w, const QString &name) {
	auto c = w->findChild<T *>(name);
	CHECK(c);
	return c;
}

void click(QWidget *w, const QString &name) {
	auto b = get<QAbstractButton>(w, name);
	CHECK(b->isVisible() && b->isEnabled());
	QTest::mouseClick(b, Qt::LeftButton);
	events();
}

void pick(QDialog *d, const QString &name, const QString &file) {
	click(d, name);
	const auto picker = d->findChild<QFileDialog *>();
	CHECK(picker && picker->isVisible());
	get<QLineEdit>(picker, FG("fileNameEdit"))->setText(file);
	events();
	// QFileDialog::accept() is a protected override. Trigger the public
	// QDialog interface and the virtual validation/fileSelected path.
	static_cast<QDialog *>(picker)->accept();
	events();
	CHECK(!d->findChild<QFileDialog *>());
}

void tab(QDialog *d, int index) {
	auto t = get<QTabWidget>(d, FG("toolsTabs"));
	auto bar = t->tabBar();
	QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(index).center());
	events();
	CHECK(t->currentIndex() == index);
}

int main(int argc, char **argv) {
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication app(argc, argv);
	CHECK(argc >= 2);
	QTemporaryDir temp;
	CHECK(temp.isValid());
	QList<QUrl> opened;
	Context ctx{temp.path(), 41, [&](const QUrl &url) { opened.append(url); return true; }};
	Context other{temp.path(), 42};
	const auto font = app.arguments().at(1);
	const auto file = temp.filePath(FG("bookmarks.html"));
	const auto invalid = temp.filePath(FG("invalid.ttf"));
	const auto fixture = QByteArray(
		"<!DOCTYPE NETSCAPE-Bookmark-file-1>\r\n"
		"<DL><p>\r\n"
		"    <DT><A HREF=\"https://example.org/i?p=1&amp;b=2\" ADD_DATE=\"15\" ICON=\"data:image/png;abc\">Кофе &amp; чай</A>\r\n"
		"    <DT><A HREF=\"https://example.org/i?p=1&amp;b=2\">Same</A>\r\n"
		"    <DT><A HREF=\"https://other.example.net/\">Other</A>\r\n"
		"    <DT><A HREF=\"file:///etc/passwd\">local</A>\r\n"
		"    <DT><A HREF=\"javascript:alert(1)\">bad</A>\r\n"
		"    <DT><A HREF=\"https://u:pw@evil.org\">auth</A>\r\n"
		"    <DT><A HREF=\"https://example.net/?access_token=do-not-store\">x</A>\r\n"
		"</DL><p>\r\n");
	for (const auto &target : { file, invalid }) {
		QFile out(target);
		CHECK(out.open(QIODevice::WriteOnly));
		CHECK(out.write(fixture) == fixture.size());
	}
	CHECK(!RoomForGlobe(160,44,true));
	CHECK(!RoomForGlobe(800,44,false));
	CHECK(RoomForGlobe(176,44,true));
	CHECK(!SafeUrl(FG("javascript:alert(1)")).isValid());
	CHECK(!SafeUrl(FG("file:///C:/Windows/a")).isValid());
	CHECK(!SafeUrl(FG("tg://resolve?domain=x")).isValid());
	CHECK(!SafeUrl(FG("https://a.com/%0D%0Atest")).isValid());
	CHECK(!SafeUrl(FG("https://user:pw@a.com")).isValid());
	CHECK(!SafeUrl(FG("https://a.com/path#token=test")).isValid());
	CHECK(!SearchUrl(4, FG("abc")).isValid());
	CHECK(!SearchUrl(0, FG(" ")).isValid());
	CHECK(SearchUrl(1, FG("а +&/")).toEncoded() == "https://duckduckgo.com/?q=%D0%B0%20%2B%26%2F");
	CHECK(SearchUrl(2, FG("test")).host() == FG("ya.ru"));
	CHECK(ReadExport(fixture, {}).entries.size() == 2);
	CHECK(ReadExport(fixture, {}).skipped == 5);
	CHECK(ReadExport(fixture, {}).entries.front().title == FG("Кофе & чай"));
	CHECK(ReadExport(fixture, {}).entries.front().url.toEncoded() == "https://example.org/i?p=1&b=2");
	CHECK(ReadExport(QByteArray(MaxHtml+1, 'X'), {}).entries.isEmpty());
	CHECK(ReadExport(QByteArray("not-an-export"), {}).entries.isEmpty());
	QByteArray big = "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n";
	for (int i = 0; i < MaxBookmarks+10; ++i) big += "<DT><A HREF=\"https://example.org/" + QByteArray::number(i) + "\">1</A>\n";
	CHECK(ReadExport(big, {}).entries.size() == MaxBookmarks);
	CHECK(ReadExport(big, {}).skipped == 10);
	CHECK(CleanAlias(FG("@fresh_demo")) == FG("fresh_demo"));
	CHECK(CleanAlias(FG("xx\nexample")).isEmpty());
	CHECK(CleanAlias(FG("<a href>")).isEmpty());
	CHECK(CleanAlias(QString(33,QChar(65))).isEmpty());
	CHECK(ReadFile(file, 25).isEmpty());
	CHECK(!SaveFont(fixture, temp.path()));
	CHECK(!SaveFont(QByteArray(MaxFont+1, 'X'), temp.path()));
	CHECK(!Save({temp.path(), 0}, {}));
	CHECK(AccountFile(ctx) != AccountFile(other));
	CHECK(StartupFamily(FG("Backup"), temp.path()) == FG("Backup"));

	QWidget host;
	host.resize(600, 400);
	auto globe = MakeGlobe(&host, ctx, [](bool) { return QColor(49, 102, 151); });
	globe->move(50, 40);
	host.show();
	events();
	CHECK(!MakeSelfPreview(&host, ctx, true));
	click(&host, FG("freshGlobe"));
	auto d = get<QDialog>(&host, FG("freshPanel"));
	CHECK(d->isVisible());
	CHECK(opened.isEmpty() && !QFile::exists(AccountFile(ctx)));
	ShowPanel(&host, ctx);
	CHECK(host.findChildren<QDialog *>(FG("freshPanel")).size() == 1);
	auto query = get<QLineEdit>(d, FG("query"));
	CHECK(query->text().isEmpty());
	query->setText(FG("c++ & qt"));
	events();
	CHECK(opened.isEmpty());
	click(d, FG("search"));
	CHECK(opened.size() == 1 && opened.back().toEncoded() == "https://www.google.com/search?q=c%2B%2B%20%26%20qt");
	QTest::keyClick(query, Qt::Key_Return);
	events();
	CHECK(opened.size() == 2);
	query->clear();
	auto list = get<QListWidget>(d, FG("bookmarks"));
	pick(d, FG("import"), file);
	CHECK(list->count() == 0 && opened.size() == 2 && !QFile::exists(AccountFile(ctx)));
	click(d, FG("acceptImport"));
	CHECK(list->count() == 2 && Load(ctx).entries.size() == 2);
	CHECK(Load(other).entries.isEmpty() && opened.size() == 2);
	CHECK(ReadExport(fixture, Load(ctx).entries).entries.isEmpty());
	const auto persisted = ReadFile(AccountFile(ctx), MaxHtml);
	CHECK(!persisted.contains("data:image") && !persisted.contains("token") && !persisted.contains("c++"));
	if (argc > 2) CHECK(d->grab().save(app.arguments().at(2) + FG("/search.png")));
	auto filter = get<QLineEdit>(d, FG("filter"));
	filter->setText(FG("other"));
	CHECK(list->count() == 1 && opened.size() == 2);
	click(d, FG("copy"));
	CHECK(QApplication::clipboard()->text() == FG("https://other.example.net/"));
	click(d, FG("visit"));
	CHECK(opened.size() == 3 && opened.back().host() == FG("other.example.net"));
	click(d, FG("remove"));
	CHECK(list->count() == 0 && Load(ctx).entries.size() == 1);
	filter->clear();
	CHECK(list->count() == 1);
	tab(d, 1);
	pick(d, FG("chooseFont"), invalid);
	CHECK(!get<QAbstractButton>(d, FG("saveFont"))->isEnabled());
	pick(d, FG("chooseFont"), font);
	CHECK(StartupFamily(FG("Backup"), temp.path()) == FG("Backup"));
	if (argc > 2) CHECK(d->grab().save(app.arguments().at(2) + FG("/font.png")));
	click(d, FG("saveFont"));
	CHECK(StartupFamily(FG("Backup"), temp.path()) != FG("Backup"));
	qputenv("FRESHGRAM_SKIP_FONT", "1");
	CHECK(StartupFamily(FG("Backup"), temp.path()) == FG("Backup"));
	qunsetenv("FRESHGRAM_SKIP_FONT");
	click(d, FG("resetFont"));
	CHECK(StartupFamily(FG("Backup"), temp.path()) == FG("Backup"));
	tab(d, 2);
	auto alias = get<QLineEdit>(d, FG("alias"));
	alias->setText(FG("not valid"));
	CHECK(!get<QAbstractButton>(d, FG("saveProfile"))->isEnabled());
	alias->setText(FG("fresh_demo"));
	click(d, FG("caption"));
	click(d, FG("saveProfile"));
	CHECK(Load(ctx).profile.alias == FG("fresh_demo") && Load(ctx).profile.caption);
	CHECK(Load(other).profile.alias.isEmpty());
	CHECK(!MakeSelfPreview(&host, ctx, false));
	CHECK(!MakeSelfPreview(&host, other, true));
	auto card = MakeSelfPreview(&host, ctx, true);
	CHECK(card && card->accessibleName().contains(FG("Локально · FreshGram")));
	if (argc > 2) CHECK(d->grab().save(app.arguments().at(2) + FG("/profile.png")));
	d->close();
	events();
	CHECK(!host.findChild<QDialog *>(FG("freshPanel")));
	// Check compact mode: shortcut still opens the panel with a hidden globe.
	globe->hide();
	host.activateWindow();
	host.setFocus();
	events();
	QTest::keyClick(&host, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
	events();
	d = get<QDialog>(&host, FG("freshPanel"));
	CHECK(get<QLineEdit>(d, FG("query"))->text().isEmpty());
	CHECK(get<QListWidget>(d, FG("bookmarks"))->count() == 1);
	tab(d, 2);
	CHECK(get<QLineEdit>(d, FG("alias"))->text() == FG("fresh_demo"));
	click(d, FG("resetProfile"));
	CHECK(!MakeSelfPreview(&host, ctx, true) && Load(ctx).entries.size() == 1);
	d->close();
	events();
	CHECK(opened.size() == 3);
	QFile bad(AccountFile(ctx));
	CHECK(bad.open(QIODevice::WriteOnly));
	CHECK(bad.write("{broken") == 7);
	bad.close();
	CHECK(Load(ctx).entries.isEmpty() && Load(ctx).profile.alias.isEmpty());
	std::printf("PASS: %d checks; Qt %s; browser sink (no external requests).\n", count, qVersion());
	return 0;
}
