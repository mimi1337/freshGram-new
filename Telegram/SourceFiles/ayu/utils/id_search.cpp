#include "ayu/utils/id_search.h"

#include "ayu/data/known_users.h"
#include "data/data_user.h"

namespace FreshIdSearch {
namespace {

[[nodiscard]] bool IsNumeric(const QString &str) {
	if (str.isEmpty()) {
		return false;
	}
	for (const auto &ch : str) {
		if (!ch.isDigit()) {
			return false;
		}
	}
	return true;
}

// WHY: QChar::digitValue on a long run of digits still parses to a value Qt
// would silently wrap to zero, and a zero id then reaches the network search.
[[nodiscard]] bool ParseId(const QString &text, qint64 &out) {
	if (!IsNumeric(text)) {
		return false;
	}
	auto ok = false;
	const auto value = text.toLongLong(&ok);
	if (!ok || value <= 0) {
		return false;
	}
	out = value;
	return true;
}

} // namespace

Query Parse(const QString &query) {
	if (query.startsWith(u"id:"_q, Qt::CaseInsensitive)
		|| query.startsWith(u"id "_q, Qt::CaseInsensitive)) {
		const auto idPart = query.mid(3).trimmed();
		if (idPart.startsWith(u"-100"_q)) {
			const auto chatId = idPart.mid(4);
			if (auto id = qint64(); ParseId(chatId, id)) {
				return { Type::ChatOnly, id };
			}
			return {};
		}
		if (idPart.length() >= 5) {
			if (auto id = qint64(); ParseId(idPart, id)) {
				return { Type::Both, id };
			}
		}
		return {};
	}

	if (query.startsWith(u"-100"_q)) {
		const auto idPart = query.mid(4);
		if (auto id = qint64(); ParseId(idPart, id)) {
			return { Type::ChatOnly, id };
		}
		return {};
	}

	if (query.length() >= 5) {
		if (auto id = qint64(); ParseId(query, id)) {
			return { Type::UserOnly, id };
		}
	}

	return {};
}

UserData *FindUser(
		not_null<Main::Session*> session,
		const Query &query) {
	if (!query.canBeUser() || query.id <= 0) {
		return nullptr;
	}
	return FreshUsers::find(session, UserId(query.id));
}

} // namespace FreshIdSearch
