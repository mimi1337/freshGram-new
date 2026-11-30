// This is the source code of freshGram.
#include "ayu/ui/boxes/gemini_translator_box.h"

#include "lang_auto.h"
#include "ayu/ayu_settings.h"
#include "ayu/features/translator/implementations/gemini.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <algorithm>
#include <vector>

namespace AyuUi {
namespace {

constexpr auto kMaxShownModels = 12;
constexpr auto kMaxApiKeyLength = 512;
constexpr auto kMaxModelLength = 256;
constexpr auto kMaxPromptLength = 8192;

struct BoxState {
	std::vector<Ayu::Translator::GeminiModelInfo> models;
	bool loading = false;
	rpl::variable<QString> loadLabel;
	rpl::variable<QString> statusText;
	rpl::variable<QString> currentModel;
	QPointer<Ui::InputField> filterField;
	QPointer<Ui::VerticalLayout> listLayout;
	QPointer<Ui::SlideWrap<Ui::VerticalLayout>> modelsWrap;
};

} // namespace

void GeminiTranslatorBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(tr::fresh_GeminiSettingsTitle());
	box->setWidth(st::boxWideWidth);

	const auto content = box->verticalLayout();
	auto &settings = AyuSettings::getInstance();
	const auto defaultPrompt = Ayu::Translator::GeminiTranslator::defaultSystemPrompt();
	const auto initialModel = settings.geminiModel().trimmed().isEmpty()
		? u"gemini-2.5-flash"_q
		: settings.geminiModel().trimmed();
	const auto initialPrompt = settings.geminiSystemPrompt().trimmed().isEmpty()
		? defaultPrompt
		: settings.geminiSystemPrompt();

	const auto state = box->lifetime().make_state<BoxState>();
	state->currentModel = initialModel;

	Ui::AddSubsectionTitle(content, tr::fresh_GeminiApiKeyTitle());
	const auto apiKeyWrap = content->add(
		object_ptr<Ui::RpWidget>(content),
		st::boxRowPadding);
	apiKeyWrap->resize(apiKeyWrap->width(), st::defaultInputField.heightMin);
	const auto apiKeyField = Ui::CreateChild<Ui::PasswordInput>(
		apiKeyWrap,
		st::defaultInputField,
		tr::fresh_GeminiApiKeyPlaceholder(),
		settings.geminiApiKey());
	apiKeyWrap->sizeValue(
	) | rpl::on_next([=](QSize size) {
		apiKeyField->resize(size.width(), st::defaultInputField.heightMin);
	}, apiKeyWrap->lifetime());
	apiKeyField->setMaxLength(kMaxApiKeyLength);
	Ui::AddSkip(content);
	Ui::AddDividerText(content, tr::fresh_GeminiApiKeyAbout());

	Ui::AddSkip(content);
	Ui::AddSubsectionTitle(content, tr::fresh_GeminiModelTitle());
	const auto modelField = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::SingleLine,
			tr::fresh_GeminiModelPlaceholder(),
			initialModel),
		st::boxRowPadding);
	modelField->setMaxLength(kMaxModelLength);
	modelField->changes(
	) | rpl::on_next([=] {
		state->currentModel = modelField->getLastText().trimmed();
	}, modelField->lifetime());

	const auto loadButton = Settings::AddButtonWithLabel(
		content,
		tr::fresh_GeminiLoadModels(),
		state->loadLabel.value(),
		st::settingsButtonNoIcon);

	const auto statusWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			content,
			object_ptr<Ui::FlatLabel>(
				content,
				state->statusText.value(),
				st::boxDividerLabel)),
		st::boxRowPadding);
	statusWrap->toggleOn(
		state->statusText.value(
		) | rpl::map([](const QString &text) {
			return !text.isEmpty();
		}),
		anim::type::instant);

	state->modelsWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			content,
			object_ptr<Ui::VerticalLayout>(content)));
	state->modelsWrap->hide(anim::type::instant);

	const auto modelsBody = state->modelsWrap->entity();
	state->filterField = modelsBody->add(
		object_ptr<Ui::InputField>(
			modelsBody,
			st::defaultInputField,
			Ui::InputField::Mode::SingleLine,
			tr::fresh_GeminiModelsFilter()),
		st::boxRowPadding);
	state->listLayout = modelsBody->add(
		object_ptr<Ui::VerticalLayout>(modelsBody));

	const auto rebuildList = [=] {
		if (!state->listLayout || !state->filterField) {
			return;
		}
		while (state->listLayout->count() > 0) {
			delete state->listLayout->widgetAt(0);
		}
		const auto query = state->filterField->getLastText().trimmed();
		auto matched = 0;
		auto shown = 0;
		for (const auto &model : state->models) {
			const auto matches = query.isEmpty()
				|| model.id.contains(query, Qt::CaseInsensitive)
				|| model.displayName.contains(query, Qt::CaseInsensitive);
			if (!matches) {
				continue;
			}
			++matched;
			if (shown >= kMaxShownModels) {
				continue;
			}
			++shown;
			const auto row = Settings::AddButtonWithLabel(
				state->listLayout,
				rpl::single(model.id),
				state->currentModel.value(
				) | rpl::map([id = model.id, display = model.displayName](
						const QString &current) {
					if (current == id) {
						return u"✓"_q;
					}
					return (display != id) ? display : QString();
				}),
				st::settingsButtonNoIcon);
			row->addClickHandler([=, id = model.id] {
				modelField->setText(id);
				modelField->hideError();
				state->currentModel = id;
			});
		}
		if (matched > kMaxShownModels) {
			state->listLayout->add(
				object_ptr<Ui::FlatLabel>(
					state->listLayout,
					tr::fresh_GeminiModelsMore(
						tr::now,
						lt_amount,
						QString::number(shown),
						lt_total,
						QString::number(matched)),
					st::boxDividerLabel),
				st::boxRowPadding);
		}
		state->listLayout->resizeToWidth(st::boxWideWidth);
	};

	state->filterField->changes(
	) | rpl::on_next(rebuildList, state->filterField->lifetime());

	loadButton->addClickHandler([=] {
		if (state->loading) {
			return;
		}
		const auto key = apiKeyField->getLastText().trimmed();
		if (key.isEmpty()) {
			apiKeyField->setFocus();
			apiKeyField->showError();
			return;
		}
		state->loading = true;
		state->loadLabel = u"…"_q;
		state->statusText = tr::fresh_GeminiLoadingModels(tr::now);
		Ayu::Translator::GeminiTranslator::instance().fetchAvailableModels(
			key,
			box.get(),
			[=](std::vector<Ayu::Translator::GeminiModelInfo> models) {
				state->loading = false;
				state->models = std::move(models);
				if (state->models.empty()) {
					state->loadLabel = u"0"_q;
					state->statusText = tr::fresh_GeminiModelsEmpty(tr::now);
					state->modelsWrap->toggle(false, anim::type::normal);
					return;
				}
				state->loadLabel = QString::number(state->models.size());
				state->statusText = tr::fresh_GeminiModelsLoaded(
					tr::now,
					lt_amount,
					QString::number(state->models.size()));
				state->filterField->setVisible(
					state->models.size() > 6);
				rebuildList();
				state->modelsWrap->toggle(true, anim::type::normal);
			},
			[=](QString error) {
				state->loading = false;
				state->loadLabel = QString();
				state->statusText = std::move(error);
			});
	});

	QObject::connect(apiKeyField, &Ui::MaskedInputField::changed, [=] {
		apiKeyField->hideError();
	});

	Ui::AddSkip(content);
	Ui::AddSubsectionTitle(content, tr::fresh_GeminiSystemPromptTitle());
	const auto promptField = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine,
			tr::fresh_GeminiSystemPromptPlaceholder(),
			initialPrompt),
		st::boxRowPadding);
	promptField->setMaxLength(kMaxPromptLength);
	promptField->setMaxHeight(st::boxMaxListHeight / 2);
	Ui::AddSkip(content);
	Ui::AddDividerText(
		content,
		tr::fresh_GeminiSystemPromptAbout(
			lt_tag,
			rpl::single(u"{to}"_q)));

	box->setFocusCallback([=] {
		if (apiKeyField->getLastText().trimmed().isEmpty()) {
			apiKeyField->setFocusFast();
		} else {
			modelField->setFocusFast();
		}
	});

	box->addLeftButton(tr::ayu_BoxActionReset(), [=] {
		modelField->setText(u"gemini-2.5-flash"_q);
		modelField->hideError();
		state->currentModel = u"gemini-2.5-flash"_q;
		promptField->setText(defaultPrompt);
	});

	const auto save = [=] {
		const auto key = apiKeyField->getLastText().trimmed();
		if (key.isEmpty()) {
			apiKeyField->setFocus();
			apiKeyField->showError();
			return;
		}
		auto model = modelField->getLastText().trimmed();
		if (model.startsWith(u"models/"_q)) {
			model = model.mid(7);
		}
		if (model.isEmpty()) {
			modelField->setFocus();
			modelField->showError();
			return;
		}
		auto prompt = promptField->getLastText().trimmed();
		if (prompt == defaultPrompt) {
			prompt.clear();
		}
		auto &s = AyuSettings::getInstance();
		s.setGeminiApiKey(key);
		s.setGeminiModel(model);
		s.setGeminiSystemPrompt(prompt);
		s.setTranslationProvider(TranslationProvider::Gemini);
		box->closeBox();
	};

	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace AyuUi
