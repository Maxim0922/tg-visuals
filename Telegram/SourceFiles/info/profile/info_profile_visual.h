#pragma once

#include "data/data_star_gift.h"

namespace Main {
class Session;
}

namespace Info::Profile {

inline constexpr auto kVisualGiftLimit = 200;

struct VisualGift {
	QString key;
	QString title;
	int number = 1;
	QByteArray source;
	std::vector<QByteArray> attributes;
};

struct VisualOptions {
	bool enabled = false;
	bool phoneEnabled = true;
	bool starsEnabled = true;
	bool premium = true;
	QString phone = u"+888"_q;
	int64 stars = 1000000;
	QString statusGift;
	std::vector<VisualGift> gifts;
};

[[nodiscard]] VisualOptions ReadVisualOptions(
	not_null<Main::Session*> session);
void WriteVisualOptions(
	not_null<Main::Session*> session,
	const VisualOptions &options);
void ResetVisualOptions(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> VisualChanges(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<VisualOptions> VisualOptionsValue(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<CreditsAmount> VisualStarsValue(
	not_null<Main::Session*> session);
[[nodiscard]] QByteArray VisualGiftSource(const MTPStarGift &gift);
[[nodiscard]] QByteArray VisualAttributeSource(
	const MTPStarGiftAttribute &value);
[[nodiscard]] std::optional<Data::StarGift> VisualGiftData(
	not_null<Main::Session*> session,
	const VisualGift &gift);
[[nodiscard]] EmojiStatusId VisualStatus(
	not_null<Main::Session*> session,
	const VisualOptions &options);

}
