// This is the source code of freshGram.
#pragma once

#include "ayu/features/translator/implementations/base.h"

#include <functional>
#include <vector>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtNetwork/QNetworkAccessManager>

namespace Ayu::Translator {

struct GeminiModelInfo {
	QString id;
	QString displayName;
};

class GeminiTranslator final : public MultiThreadTranslator {
	Q_OBJECT

public:
	static GeminiTranslator &instance();

	[[nodiscard]] static QString defaultSystemPrompt();

	[[nodiscard]] int getConcurrencyLimit() const override { return 2; }
	[[nodiscard]] int getMaxRetries() const override { return 2; }
	[[nodiscard]] int getBaseWaitTimeMs() const override { return 500; }
	[[nodiscard]] QSet<QString> supportedLanguages() const override { return {}; }

	[[nodiscard]] QPointer<QNetworkReply> startSingleTranslation(
		const MultiThreadArgs &args
	) override;

	void fetchAvailableModels(
		const QString &apiKey,
		QObject *context,
		std::function<void(std::vector<GeminiModelInfo>)> onSuccess,
		std::function<void(QString)> onFail);

private:
	explicit GeminiTranslator(QObject *parent = nullptr);

	void fetchModelsPage(
		const QString &apiKey,
		const QString &pageToken,
		int pageIndex,
		QPointer<QObject> guardContext,
		bool hasContext,
		std::vector<GeminiModelInfo> collected,
		std::function<void(std::vector<GeminiModelInfo>)> onSuccess,
		std::function<void(QString)> onFail);

	QNetworkAccessManager _nam;

};

} // namespace Ayu::Translator
