// This file is part of freshGram.
#include "ayu/features/quick_tools/panel.h"

#include "lang_auto.h"
#include <QtGui/QClipboard>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>

namespace FreshTools {
namespace {

class Panel final : public QDialog {
public:
	Panel(QWidget *parent, Tab tab, Data data, Actions actions)
	: QDialog(parent)
	, _data(std::move(data))
	, _actions(std::move(actions)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(tr::fresh_QuickTitle(tr::now));
		auto layout = new QVBoxLayout(this);
		auto tabs = new QTabWidget(this);
		layout->addWidget(tabs);
		_status = label(layout, QString());
		_status->setAccessibleName(windowTitle());
		auto browser = page(tabs, tr::fresh_QuickWeb(tr::now));
		buildBrowser(browser);
		buildProfile(page(tabs, tr::fresh_QuickProfile(tr::now)));
		buildFont(page(tabs, tr::fresh_QuickFont(tr::now)));
		connect(tabs, &QTabWidget::currentChanged, this, [this] {
			_status->clear();
		});
		tabs->setCurrentIndex(int(tab));
		if (tab == Tab::Browser) {
			_query->setFocus();
		}
	}

	~Panel() override {
		clearPreview();
	}

private:
	QVBoxLayout *page(QTabWidget *tabs, const QString &title) {
		auto widget = new QWidget(tabs);
		tabs->addTab(widget, title);
		return new QVBoxLayout(widget);
	}

	QLabel *label(QBoxLayout *layout, const QString &text) {
		auto result = new QLabel(this);
		result->setTextFormat(Qt::PlainText);
		result->setWordWrap(true);
		result->setText(text);
		layout->addWidget(result);
		return result;
	}

	QPushButton *button(QBoxLayout *layout, const QString &text, std::function<void()> click) {
		auto result = new QPushButton(text, this);
		result->setAutoDefault(false);
		layout->addWidget(result);
		connect(result, &QPushButton::clicked, this, std::move(click));
		return result;
	}

	void pick(const QString &filter, std::function<void(QString)> selected) {
		auto dialog = new QFileDialog(this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setNameFilter(filter);
		connect(dialog, &QFileDialog::fileSelected, this, std::move(selected));
		dialog->open();
	}

	bool save(Data next) {
		if (!_actions.save(next)) {
			_status->setText(tr::fresh_QuickSaveError(tr::now));
			return false;
		}
		_data = std::move(next);
		_status->setText(tr::fresh_QuickSaved(tr::now));
		return true;
	}

	void refresh() {
		_links->clear();
		const auto query = _query->text().trimmed();
		for (auto i = 0; i < _data.links.size(); ++i) {
			const auto &item = _data.links[i];
			const auto url = item.url.toDisplayString();
			if (!item.title.contains(query, Qt::CaseInsensitive)
				&& !url.contains(query, Qt::CaseInsensitive)) {
				continue;
			}
			auto row = new QListWidgetItem(item.title + QStringLiteral("  ·  ")
				+ item.url.host(), _links);
			row->setData(Qt::UserRole, i);
			row->setToolTip(url.toHtmlEscaped());
		}
		_count->setText(tr::fresh_QuickBookmarks(tr::now)
			+ QStringLiteral("  %1 / %2").arg(_links->count()).arg(_data.links.size()));
	}

	void openUrl(const QUrl &url) {
		if (url.isEmpty() || !_actions.open(url)) {
			_status->setText(tr::fresh_QuickOpenError(tr::now));
		} else {
			_status->clear();
		}
	}

	void buildBrowser(QVBoxLayout *layout) {
		auto row = new QHBoxLayout();
		layout->addLayout(row);
		auto engine = new QComboBox(this);
		engine->addItems({ QStringLiteral("Google"), QStringLiteral("DuckDuckGo"),
			QStringLiteral("Bing") });
		engine->setCurrentIndex(_data.engine);
		row->addWidget(engine);
		connect(engine, qOverload<int>(&QComboBox::activated), this, [=, this](int index) {
			auto next = _data;
			next.engine = index;
			if (!save(std::move(next))) {
				engine->setCurrentIndex(_data.engine);
			}
		});
		_query = new QLineEdit(this);
		_query->setPlaceholderText(tr::fresh_QuickQuery(tr::now));
		_query->setClearButtonEnabled(true);
		_query->setMaxLength(4096);
		row->addWidget(_query, 1);
		const auto go = [this] { openUrl(Destination(_query->text(), _data.engine)); };
		connect(_query, &QLineEdit::returnPressed, this, go);
		button(row, tr::fresh_QuickGo(tr::now), go);
		_count = label(layout, QString());
		_links = new QListWidget(this);
		_links->setUniformItemSizes(true);
		layout->addWidget(_links, 1);
		connect(_query, &QLineEdit::textChanged, this, [this] {
			_status->clear();
			refresh();
		});
		connect(_links, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
			openUrl(_data.links.at(item->data(Qt::UserRole).toInt()).url);
		});
		auto tools = new QHBoxLayout();
		layout->addLayout(tools);
		button(tools, tr::fresh_QuickImport(tr::now), [this] {
			pick(QStringLiteral("HTML (*.html *.htm)"), [this](const QString &path) {
				auto next = _data;
				const auto added = ImportHtml(next, ReadBounded(path, kMaxHtml));
				if (!added) {
					_status->setText(tr::fresh_QuickNoNew(tr::now));
				} else if (save(std::move(next))) {
					_query->clear();
					refresh();
					_status->setText(tr::fresh_QuickAdded(tr::now)
						+ QStringLiteral(" %1").arg(added));
				}
			});
		});
		button(tools, tr::fresh_QuickAdd(tr::now), [this] {
			const auto url = Destination(_query->text(), _data.engine);
			if (url.isEmpty() || url.toEncoded().size() > 4096
				|| _data.links.size() >= kMaxBookmarks) {
				_status->setText(tr::fresh_QuickNoNew(tr::now));
				return;
			}
			for (const auto &item : _data.links) {
				if (item.url == url) {
					_status->setText(tr::fresh_QuickNoNew(tr::now));
					return;
				}
			}
			auto next = _data;
			next.links.prepend(Bookmark{ _query->text().trimmed().left(160), url });
			if (save(std::move(next))) {
				_query->clear();
				refresh();
				_links->setCurrentRow(0);
			}
		});
		auto remove = button(tools, tr::fresh_QuickRemove(tr::now), [this] {
			if (const auto item = _links->currentItem()) {
				auto next = _data;
				next.links.removeAt(item->data(Qt::UserRole).toInt());
				if (save(std::move(next))) {
					refresh();
				}
			}
		});
		remove->setEnabled(false);
		connect(_links, &QListWidget::currentRowChanged, this, [=](int row) {
			remove->setEnabled(row >= 0);
		});
		button(tools, tr::fresh_QuickClean(tr::now), [this] {
			const auto item = _links->currentItem();
			const auto url = item
				? _data.links.at(item->data(Qt::UserRole).toInt()).url
				: WebUrl(_query->text());
			if (!url.isEmpty()) {
				QApplication::clipboard()->setText(CleanLink(url).toString(QUrl::FullyEncoded));
				_status->setText(tr::fresh_QuickCopied(tr::now));
			} else {
				_status->setText(tr::fresh_QuickOpenError(tr::now));
			}
		});
		label(layout, tr::fresh_QuickWebHint(tr::now));
		refresh();
	}

	void buildProfile(QVBoxLayout *layout) {
		label(layout, tr::fresh_QuickLocal(tr::now));
		auto alias = new QLineEdit(_data.alias, this);
		alias->setMaxLength(33);
		alias->setPlaceholderText(QStringLiteral("@username"));
		layout->addWidget(alias);
		auto badge = new QCheckBox(tr::fresh_QuickBadge(tr::now), this);
		badge->setChecked(_data.badge);
		layout->addWidget(badge);
		auto preview = label(layout, QString());
		const auto update = [=] {
			const auto name = Alias(alias->text());
			preview->setText((name.isEmpty() ? QString()
				: QStringLiteral("💎 @") + name + QStringLiteral("\n"))
				+ (badge->isChecked() ? tr::fresh_QuickVerified(tr::now) : QString()));
		};
		connect(alias, &QLineEdit::textChanged, this, update);
		connect(badge, &QCheckBox::toggled, this, update);
		update();
		layout->addStretch();
		button(layout, tr::fresh_QuickSave(tr::now), [=, this] {
			auto next = _data;
			next.alias = Alias(alias->text());
			if (next.alias.isEmpty() && !alias->text().trimmed().isEmpty()) {
				_status->setText(tr::fresh_QuickInvalid(tr::now));
				return;
			}
			next.badge = badge->isChecked();
			save(std::move(next));
		});
	}

	void clearPreview() {
		if (_previewId >= 0) {
			QFontDatabase::removeApplicationFont(_previewId);
			_previewId = -1;
		}
		_fontBytes.clear();
		_family.clear();
	}

	void buildFont(QVBoxLayout *layout) {
		label(layout, tr::fresh_QuickFontHint(tr::now));
		auto sample = label(layout, tr::fresh_QuickSample(tr::now));
		sample->setAlignment(Qt::AlignCenter);
		auto family = label(layout, QString());
		family->setAlignment(Qt::AlignCenter);
		layout->addStretch();
		auto apply = button(layout, tr::fresh_QuickApply(tr::now), [this] {
			if (!_fontBytes.isEmpty() && !_actions.applyFont(_fontBytes, _family)) {
				_status->setText(tr::fresh_QuickSaveError(tr::now));
			}
		});
		apply->setEnabled(false);
		const auto choose = button(layout, tr::fresh_QuickChoose(tr::now), [=, this] {
			pick(QStringLiteral("OpenType / TrueType (*.otf *.ttf)"), [=, this](const QString &path) {
				sample->setFont(font());
				family->clear();
				clearPreview();
				apply->setEnabled(false);
				_fontBytes = ReadBounded(path, kMaxFont);
				_previewId = QFontDatabase::addApplicationFontFromData(_fontBytes);
				if (_previewId >= 0) {
					_family = QFontDatabase::applicationFontFamilies(_previewId).value(0);
				}
				if (_family.isEmpty()) {
					clearPreview();
					_status->setText(tr::fresh_QuickFontError(tr::now));
					return;
				}
				auto chosen = font();
				chosen.setFamily(_family);
				if (chosen.pointSizeF() > 0) {
					chosen.setPointSizeF(chosen.pointSizeF() * 1.4);
				}
				sample->setFont(chosen);
				family->setText(_family);
				apply->setEnabled(true);
				_status->clear();
			});
		});
		layout->removeWidget(choose);
		layout->insertWidget(layout->indexOf(apply), choose);
		button(layout, tr::fresh_QuickReset(tr::now), [this] {
			if (!_actions.applyFont({}, {})) {
				_status->setText(tr::fresh_QuickSaveError(tr::now));
			}
		});
	}

	Data _data;
	Actions _actions;
	QLabel *_status = nullptr;
	QLabel *_count = nullptr;
	QLineEdit *_query = nullptr;
	QListWidget *_links = nullptr;
	int _previewId = -1;
	QByteArray _fontBytes;
	QString _family;
};

} // namespace

QDialog *CreatePanel(QWidget *parent, Tab tab, Data initial, Actions actions) {
	return new Panel(parent, tab, std::move(initial), std::move(actions));
}

} // namespace FreshTools
