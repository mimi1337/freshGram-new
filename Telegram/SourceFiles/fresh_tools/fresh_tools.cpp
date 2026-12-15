// SPDX-License-Identifier: GPL-3.0-or-later
#include "model.h"

#include <QtCore/QPointer>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QFontDatabase>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QShortcut>
#else
#include <QtWidgets/QShortcut>
#endif
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>

#define FG(x) QStringLiteral(x)
namespace FreshTools {
namespace {

class Globe final : public QAbstractButton {
public:
	Globe(QWidget *parent, std::function<QColor(bool)> color)
	: QAbstractButton(parent), _color(std::move(color)) {
		setObjectName(FG("freshGlobe"));
		setAccessibleName(FG("Поиск, закладки и оформление FreshGram"));
		setToolTip(FG("Поиск и инструменты  ·  Ctrl+Alt+J"));
		setCursor(Qt::PointingHandCursor);
		setFixedSize(44, 46);
	}

private:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.translate(width() / 2., height() / 2.);
		const auto scale = width() / 44.;
		p.scale(scale, scale);
		const auto lit = underMouse() || hasFocus() || isDown();
		const auto ink = _color(lit);
		if (lit) {
			auto bg = ink;
			bg.setAlpha(isDown() ? 54 : 28);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			p.drawEllipse(QPointF(), 18., 18.);
		}
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(ink, 1.85, Qt::SolidLine, Qt::RoundCap));
		p.drawEllipse(QPointF(), 9.8, 9.8);
		p.drawEllipse(QPointF(), 4.1, 9.8);
		p.drawLine(QPointF(-9., 0.), QPointF(9., 0.));
	}
	std::function<QColor(bool)> _color;
};

class Card final : public QWidget {
public:
	explicit Card(QWidget *parent, Profile profile) : QWidget(parent) {
		setObjectName(FG("freshCard"));
		setMinimumHeight(150);
		setProfile(std::move(profile));
	}
	void setProfile(Profile profile) {
		_profile = std::move(profile);
		setAccessibleName(FG("Локально · FreshGram. Макет профиля, не верификация. @") + _profile.alias);
		update();
	}

private:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const auto r = QRectF(rect()).adjusted(4., 4., -4., -4.);
		QLinearGradient wash(r.topLeft(), r.bottomRight());
		wash.setColorAt(0., QColor(38, 48, 89));
		wash.setColorAt(.6, QColor(50, 42, 95));
		wash.setColorAt(1., QColor(26, 86, 100));
		QPainterPath path;
		path.addRoundedRect(r, 16., 16.);
		p.fillPath(path, wash);
		p.setClipPath(path);
		p.setPen(QPen(QColor(130, 243, 227, 35), 1.));
		for (int i = 0; i != 11; ++i) {
			p.drawEllipse(QPointF(width() - 28., 34.), 31. + 8. * i, 20. + 8. * i);
		}
		if (width() > 240) {
			p.save();
			p.translate(width() - 41., 42.);
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(181, 247, 252));
			p.drawPolygon(QPolygonF(QVector<QPointF>{ {-18., -5.}, { -9., -14.}, { 9., -14.}, {18., -5.} }));
			p.setBrush(QColor(57, 189, 212));
			p.drawPolygon(QPolygonF(QVector<QPointF>{ {-18., -5.}, { 0., 15.}, { 18., -5.} }));
			p.setBrush(QColor(125, 237, 229));
			p.drawPolygon(QPolygonF(QVector<QPointF>{ {-8., -5.}, { 0., 15.}, { 8., -5.} }));
			p.restore();
		}
		auto f = font();
		f.setPixelSize(12);
		f.setWeight(QFont::DemiBold);
		p.setFont(f);
		p.setPen(QColor(148, 242, 230));
		p.drawText(19, 29, FG("Локально · FreshGram"));
		f.setPixelSize(22);
		p.setFont(f);
		p.setPen(Qt::white);
		const auto alias = FG("@") + (_profile.alias.isEmpty() ? FG("your_name") : _profile.alias);
		p.drawText(18, 59, p.fontMetrics().elidedText(alias, Qt::ElideRight, qMax(10, width() - 90)));
		f.setPixelSize(12);
		f.setWeight(QFont::Normal);
		p.setFont(f);
		p.setPen(QColor(232, 234, 255));
		const auto message = _profile.caption
			? FG("Макет: «Этот аккаунт подтверждён руководством freshGram»")
			: FG("Коллекционный стиль • только на этом устройстве");
		p.drawText(QRect(19, 70, width() - 38, 49), Qt::TextWordWrap | Qt::AlignTop, message);
		p.setPen(QColor(148, 242, 230));
		p.drawText(19, height() - 18, FG("Не NFT и не верификация"));
	}
	Profile _profile;
};

QLabel *Label(const QString &s, const QString &name = {}) {
	auto result = new QLabel();
	result->setTextFormat(Qt::PlainText);
	result->setText(s);
	result->setObjectName(name);
	result->setWordWrap(true);
	return result;
}

QPushButton *Button(const QString &text, const QString &name, bool primary = false) {
	auto result = new QPushButton(text);
	result->setObjectName(name);
	result->setAutoDefault(false);
	result->setCursor(Qt::PointingHandCursor);
	result->setProperty("mainAction", primary);
	return result;
}

QLineEdit *Input(const QString &name, const QString &hint, int limit) {
	auto field = new QLineEdit();
	field->setObjectName(name);
	field->setPlaceholderText(hint);
	field->setAccessibleName(hint);
	field->setMaxLength(limit);
	field->setClearButtonEnabled(true);
	return field;
}

QVBoxLayout *Page(QTabWidget *tabs, const QString &title) {
	auto page = new QWidget(tabs);
	auto box = new QVBoxLayout(page);
	box->setContentsMargins(0, 12, 0, 0);
	box->setSpacing(10);
	tabs->addTab(page, title);
	return box;
}

class Panel final : public QDialog {
public:
	Panel(QWidget *parent, const Context &ctx)
	: QDialog(parent), _ctx(ctx), _state(Load(ctx)) {
		setObjectName(FG("freshPanel"));
		setWindowTitle(FG("FreshGram  ·  Инструменты"));
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowModality(Qt::WindowModal);
		auto box = new QVBoxLayout(this);
		box->setContentsMargins(22, 19, 22, 16);
		box->setSpacing(10);
		auto head = new QHBoxLayout();
		head->addWidget(Label(FG("FreshGram"), FG("brand")));
		head->addStretch();
		head->addWidget(Label(FG("ИНСТРУМЕНТЫ"), FG("tag")));
		box->addLayout(head);
		auto tabs = new QTabWidget(this);
		tabs->setObjectName(FG("toolsTabs"));
		box->addWidget(tabs, 1);
		_status = Label({}, FG("freshStatus"));
		_status->setMinimumHeight(35);
		box->addWidget(_status);
		buildWeb(Page(tabs, FG("Браузер")));
		buildFont(Page(tabs, FG("Шрифт")));
		buildProfile(Page(tabs, FG("Мой профиль")));
		connect(tabs, &QTabWidget::currentChanged, this, [this](int) {
			_status->clear();
		});
		setStyleSheet(FG(R"QSS(
			QDialog#freshPanel { background:#101824; }
			QDialog#freshPanel QWidget { color:#e9eff9; font-size:14px; }
			QDialog#freshPanel QLabel { color:#b0c1d4; }
			QDialog#freshPanel QLabel#brand { font-size:23px; font-weight:700; color:#f7faff; }
			QDialog#freshPanel QLabel#tag { font-size:11px; color:#74e9d2; font-weight:700; }
			QDialog#freshPanel QLabel#freshStatus { color:#74e9d2; font-size:13px; }
			QDialog#freshPanel QLabel#fontSample { background:#1a2738; padding:16px; border-radius:12px; font-size:21px; color:white; }
			QDialog#freshPanel QTabWidget::pane { border:0; }
			QDialog#freshPanel QTabBar::tab { background:#101824; color:#91a7bc; padding:10px 13px; border-bottom:2px solid #253245; }
			QDialog#freshPanel QTabBar::tab:selected { color:#8defda; border-bottom:2px solid #68e3c7; }
			QDialog#freshPanel QPushButton, QDialog#freshPanel QComboBox { color:#e9eff9; background:#26384d; border:1px solid #31485d; border-radius:9px; min-height:32px; padding:1px 11px; }
			QDialog#freshPanel QComboBox QAbstractItemView { background:#26384d; selection-background-color:#3b506a; }
			QDialog#freshPanel QPushButton:hover { background:#364d66; }
			QDialog#freshPanel QPushButton[mainAction="true"] { color:#062822; background:#74e9d2; font-weight:600; }
			QDialog#freshPanel QPushButton[mainAction="true"]:hover { background:#a2f5e4; }
			QDialog#freshPanel QPushButton:disabled { background:#1a2635; color:#798ca3; border-color:#26374c; }
			QDialog#freshPanel QLineEdit, QDialog#freshPanel QListWidget { border:1px solid #324457; background:#152232; border-radius:10px; padding:7px; selection-background-color:#356359; }
			QDialog#freshPanel QLineEdit:focus, QDialog#freshPanel QPushButton:focus { border:1px solid #74e9d2; }
			QDialog#freshPanel QListWidget::item { padding:7px; border-radius:6px; }
			QDialog#freshPanel QListWidget::item:selected { background:#30485e; }
		)QSS"));
		resize(568, 570);
		_query->setFocus();
		refresh();
	}

	~Panel() override {
		if (_previewId >= 0) QFontDatabase::removeApplicationFont(_previewId);
	}

private:
	void browse(bool font) {
		auto dialog = new QFileDialog(this, font ? FG("Выбрать шрифт") : FG("Экспорт закладок"));
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setNameFilter(font ? FG("Шрифты (*.ttf *.otf)") : FG("Экспорт (*.html *.htm)"));
		connect(dialog, &QFileDialog::fileSelected, this, [this, font](const QString &path) {
			if (font) preview(path);
			else stage(path);
		});
		dialog->open();
	}

	bool save(const State &candidate) {
		if (!Save(_ctx, candidate)) {
			_status->setText(FG("Не удалось сохранить. Проверь место и права на запись."));
			return false;
		}
		_state = candidate;
		return true;
	}

	void open(const QUrl &url) {
		if (!url.isValid()) return;
		const bool ok = _ctx.open ? _ctx.open(url) : QDesktopServices::openUrl(url);
		_status->setText(ok ? FG("Ссылка передана браузеру.") : FG("Не удалось открыть браузер."));
	}

	void buildWeb(QVBoxLayout *box) {
		auto search = new QHBoxLayout();
		_query = Input(FG("query"), FG("Искать в интернете"), 600);
		auto engines = new QComboBox();
		engines->setObjectName(FG("engine"));
		engines->addItems({ FG("Google"), FG("DuckDuckGo"), FG("Яндекс") });
		auto go = Button(FG("Найти"), FG("search"), true);
		search->addWidget(_query, 1);
		search->addWidget(engines);
		search->addWidget(go);
		box->addLayout(search);
		box->addWidget(Label(FG("Только по кнопке или Enter. Текст чата не используется.")));
		connect(go, &QPushButton::clicked, this, [this, engines] {
			const auto url = SearchUrl(engines->currentIndex(), _query->text());
			if (url.isValid()) open(url);
			else _query->setFocus();
		});
		connect(_query, &QLineEdit::returnPressed, go, &QPushButton::click);

		auto bar = new QHBoxLayout();
		_filter = Input(FG("filter"), FG("Фильтр закладок на устройстве"), 120);
		auto load = Button(FG("Импорт HTML"), FG("import"));
		_apply = Button(FG("Добавить"), FG("acceptImport"), true);
		_apply->hide();
		bar->addWidget(_filter, 1);
		bar->addWidget(load);
		bar->addWidget(_apply);
		box->addLayout(bar);
		_list = new QListWidget();
		_list->setObjectName(FG("bookmarks"));
		_list->setUniformItemSizes(true);
		_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		_list->setTextElideMode(Qt::ElideRight);
		box->addWidget(_list, 1);
		_detail = Label({}, FG("detail"));
		_detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
		_detail->setMaximumHeight(48);
		box->addWidget(_detail);
		auto row = new QHBoxLayout();
		_drop = Button(FG("Убрать"), FG("remove"));
		_copy = Button(FG("Копировать URL"), FG("copy"));
		_visit = Button(FG("Открыть"), FG("visit"), true);
		row->addWidget(_drop);
		row->addStretch();
		row->addWidget(_copy);
		row->addWidget(_visit);
		box->addLayout(row);
		connect(load, &QPushButton::clicked, this, [this] { browse(false); });
		connect(_filter, &QLineEdit::textChanged, this, [this] { refresh(); });
		connect(_list, &QListWidget::currentRowChanged, this, [this](int) { describe(); });
		connect(_apply, &QPushButton::clicked, this, [this] {
			auto next = _state;
			next.entries.append(_pending);
			if (!save(next)) return;
			_status->setText(FG("Добавлено: %1. Хранятся локально, без синхронизации.").arg(_pending.size()));
			_pending.clear();
			_apply->hide();
			_filter->clear();
			refresh();
		});
		connect(_drop, &QPushButton::clicked, this, [this] {
			const auto idx = current();
			if (idx < 0) return;
			auto next = _state;
			next.entries.removeAt(idx);
			if (save(next)) {
				refresh();
				_status->setText(FG("Закладка удалена только из FreshGram."));
			}
		});
		connect(_copy, &QPushButton::clicked, this, [this] {
			const auto idx = current();
			if (idx < 0) return;
			QApplication::clipboard()->setText(_state.entries[idx].url.toString(QUrl::FullyEncoded));
			_status->setText(FG("Адрес скопирован."));
		});
		connect(_visit, &QPushButton::clicked, this, [this] {
			const auto idx = current();
			if (idx >= 0) open(SafeUrl(_state.entries[idx].url.toString(QUrl::FullyEncoded)));
		});
	}

	void stage(const QString &path) {
		const auto result = ReadExport(ReadFile(path, MaxHtml), _state.entries);
		_pending = result.entries;
		_apply->setVisible(!_pending.isEmpty());
		_apply->setText(FG("Добавить %1").arg(_pending.size()));
		_status->setText(_pending.isEmpty()
			? FG("Нет новых HTTP(S)-закладок. Нужен экспорт Chrome, Edge или Brave до 8 МБ.")
			: FG("Новых: %1, пропущено: %2. Файл сохраняется локально без шифрования.").arg(_pending.size()).arg(result.skipped));
	}

	int current() const {
		auto item = _list->currentItem();
		if (!item) return -1;
		const auto idx = item->data(Qt::UserRole).toInt();
		return (idx >= 0 && idx < _state.entries.size()) ? idx : -1;
	}

	void describe() {
		const auto idx = current();
		for (auto b : { _drop, _copy, _visit }) b->setEnabled(idx >= 0);
		const auto text = idx >= 0 ? _state.entries[idx].url.toString(QUrl::FullyEncoded)
			: _state.entries.isEmpty() ? FG("В Chrome, Brave или Edge экспортируй закладки в HTML. Пароли и история не нужны.")
			: FG("Нет совпадений. Очисти фильтр.");
		_detail->setText(text.left(100) + (text.size() > 100 ? FG("…") : QString()));
		_detail->setToolTip(text);
	}

	void refresh() {
		_list->clear();
		const auto term = _filter->text().trimmed();
		for (auto i = 0; i != _state.entries.size(); ++i) {
			const auto &b = _state.entries[i];
			if (!b.title.contains(term, Qt::CaseInsensitive)
					&& !b.url.toString().contains(term, Qt::CaseInsensitive)) continue;
			const auto host = b.url.host(QUrl::FullyEncoded);
			auto item = new QListWidgetItem(host + FG("   ·   ") + b.title, _list);
			item->setData(Qt::UserRole, i);
		}
		_list->setCurrentRow(_list->count() ? 0 : -1);
		describe();
	}

	void buildFont(QVBoxLayout *box) {
		box->addWidget(Label(FG("Шрифт интерфейса • для всех локальных аккаунтов")));
		_sample = Label(FG("С добрым утром!\nHow are you?   0123456789"), FG("fontSample"));
		_sample->setMinimumHeight(122);
		box->addWidget(_sample);
		box->addWidget(Label(FG("Только доверенный TTF или OTF до 12 МБ. В Windows ничего не устанавливается. Изменения вступят в силу при следующем запуске.")));
		auto row = new QHBoxLayout();
		auto choose = Button(FG("Выбрать файл"), FG("chooseFont"));
		auto reset = Button(FG("Вернуть прежний"), FG("resetFont"));
		_applyFont = Button(FG("Применить"), FG("saveFont"), true);
		_applyFont->setEnabled(false);
		row->addWidget(choose);
		row->addWidget(reset);
		row->addStretch();
		row->addWidget(_applyFont);
		box->addLayout(row);
		box->addStretch();
		connect(choose, &QPushButton::clicked, this, [this] { browse(true); });
		connect(_applyFont, &QPushButton::clicked, this, [this] {
			if (SaveFont(_fontBytes, _ctx.root)) {
				_applyFont->setEnabled(false);
				_status->setText(FG("Сохранено. Полностью закрой FreshGram и запусти снова."));
			} else _status->setText(FG("Шрифт не сохранён. Проверь доступ к папке."));
		});
		connect(reset, &QPushButton::clicked, this, [this] {
			if (!ResetFont(_ctx.root)) {
				_status->setText(FG("Не удалось сбросить шрифт."));
				return;
			}
			clearPreview();
			_status->setText(FG("При перезапуске вернётся прежний шрифт из настроек."));
		});
	}

	void clearPreview() {
		_sample->setFont(font());
		if (_previewId >= 0) QFontDatabase::removeApplicationFont(_previewId);
		_previewId = -1;
		_fontBytes.clear();
		_applyFont->setEnabled(false);
	}

	void preview(const QString &path) {
		clearPreview();
		const auto data = ReadFile(path, MaxFont);
		if (!PreviewFamily(data).isEmpty()) _previewId = QFontDatabase::addApplicationFontFromData(data);
		const auto families = (_previewId >= 0)
			? QFontDatabase::applicationFontFamilies(_previewId) : QStringList();
		if (families.isEmpty()) {
			_status->setText(FG("Не удалось прочитать этот шрифт. Предыдущий не изменён."));
			return;
		}
		_fontBytes = data;
		auto f = _sample->font();
		f.setFamily(families.front());
		_sample->setFont(f);
		_applyFont->setEnabled(true);
		_status->setText(FG("Предпросмотр: ") + families.front());
	}

	void buildProfile(QVBoxLayout *box) {
		auto card = new Card(this, _state.profile);
		box->addWidget(card);
		auto alias = Input(FG("alias"), FG("Псевдоним: буквы A–Z, цифры и _"), 33);
		alias->setText(_state.profile.alias);
		auto caption = new QCheckBox(FG("Показать строку-макет про FreshGram"));
		caption->setObjectName(FG("caption"));
		caption->setChecked(_state.profile.caption);
		auto saveProfile = Button(FG("Сохранить"), FG("saveProfile"), true);
		auto clear = Button(FG("Убрать карточку"), FG("resetProfile"));
		auto row = new QHBoxLayout();
		row->addWidget(clear);
		row->addStretch();
		row->addWidget(saveProfile);
		box->addWidget(alias);
		box->addWidget(caption);
		box->addWidget(Label(FG("Карточка видна только тебе в своём профиле на этом компьютере. Она не меняет @username и статус Telegram.")));
		box->addLayout(row);
		box->addStretch();
		const auto updateCard = [alias, caption, card, saveProfile] {
			const auto clean = CleanAlias(alias->text());
			saveProfile->setEnabled(!clean.isEmpty());
			card->setProfile({ clean, caption->isChecked() });
		};
		updateCard();
		connect(alias, &QLineEdit::textChanged, this, updateCard);
		connect(caption, &QCheckBox::toggled, this, updateCard);
		connect(saveProfile, &QPushButton::clicked, this, [this, alias, caption] {
			auto next = _state;
			next.profile = { CleanAlias(alias->text()), caption->isChecked() };
			if (save(next)) _status->setText(FG("Сохранено локально. Открой свой профиль заново."));
		});
		connect(clear, &QPushButton::clicked, this, [this, alias, caption] {
			auto next = _state;
			next.profile = {};
			if (!save(next)) return;
			alias->clear();
			caption->setChecked(false);
			_status->setText(FG("Карточка удалена. Открой профиль заново."));
		});
	}

	Context _ctx;
	State _state;
	QList<Bookmark> _pending;
	QByteArray _fontBytes;
	int _previewId = -1;
	QLabel *_status = nullptr;
	QLabel *_detail = nullptr;
	QLabel *_sample = nullptr;
	QLineEdit *_query = nullptr;
	QLineEdit *_filter = nullptr;
	QListWidget *_list = nullptr;
	QPushButton *_drop = nullptr;
	QPushButton *_copy = nullptr;
	QPushButton *_visit = nullptr;
	QPushButton *_apply = nullptr;
	QPushButton *_applyFont = nullptr;
};
} // namespace

bool RoomForGlobe(int fieldWidth, int buttonWidth, bool fieldShown) {
	return fieldShown && buttonWidth > 0 && fieldWidth >= buttonWidth * 4;
}

QWidget *MakeGlobe(QWidget *parent, Context ctx, std::function<QColor(bool)> color) {
	auto globe = new Globe(parent, std::move(color));
	const auto launch = [ctx = std::move(ctx), parent] { ShowPanel(parent, ctx); };
	QObject::connect(globe, &QAbstractButton::clicked, parent, launch);
	auto shortcut = new QShortcut(QKeySequence(FG("Ctrl+Alt+J")), parent);
	shortcut->setContext(Qt::WidgetWithChildrenShortcut);
	QObject::connect(shortcut, &QShortcut::activated, parent, launch);
	return globe;
}

QWidget *MakeSelfPreview(QWidget *parent, const Context &ctx, bool ownProfile) {
	if (!ownProfile || !ctx.owner) return nullptr;
	const auto profile = Load(ctx).profile;
	return profile.alias.isEmpty() ? nullptr : new Card(parent, profile);
}

void ShowPanel(QWidget *parent, const Context &ctx) {
	if (!parent || !ctx.owner || ctx.root.isEmpty()) return;
	if (const auto current = parent->findChild<QDialog *>(FG("freshPanel"), Qt::FindDirectChildrenOnly)) {
		current->raise();
		current->activateWindow();
		return;
	}
	(new Panel(parent, ctx))->show();
}
} // namespace FreshTools
#undef FG
