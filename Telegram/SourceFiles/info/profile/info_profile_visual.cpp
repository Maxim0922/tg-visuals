#include "info/profile/info_profile_visual.h"

#include "api/api_premium.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/components/credits.h"
#include "data/data_document.h"
#include "data/data_emoji_statuses.h"
#include "main/main_session.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Info::Profile {
namespace {

std::string Key(not_null<Main::Session*> session) {
	return "profile.visual." + std::to_string(session->uniqueId());
}

rpl::event_stream<uint64> &Changes() {
	static auto result = rpl::event_stream<uint64>();
	return result;
}

template <typename Type>
QByteArray Encode(const Type &value) {
	auto buffer = mtpBuffer();
	value.write(buffer);
	return QByteArray(
		reinterpret_cast<const char*>(buffer.data()),
		buffer.size() * sizeof(mtpPrime));
}

template <typename Type>
std::optional<Type> Decode(const QByteArray &bytes) {
	if (bytes.isEmpty() || bytes.size() % sizeof(mtpPrime)) {
		return std::nullopt;
	}
	auto buffer = mtpBuffer(bytes.size() / sizeof(mtpPrime));
	memcpy(buffer.data(), bytes.constData(), bytes.size());
	const auto end = buffer.data() + buffer.size();
	const auto *from = buffer.data();
	auto result = Type();
	return result.read(from, end) && from == end
		? std::make_optional(std::move(result))
		: std::nullopt;
}

QString StoreBytes(const QByteArray &bytes) {
	return QString::fromLatin1(bytes.toBase64());
}

QByteArray LoadBytes(const QJsonValue &value) {
	return QByteArray::fromBase64(value.toString().toLatin1());
}

}

VisualOptions ReadVisualOptions(not_null<Main::Session*> session) {
	const auto json = QJsonDocument::fromJson(
		Core::App().settings().readPref<QByteArray>(Key(session))).object();
	auto result = VisualOptions();
	result.enabled = json[u"enabled"_q].toBool(false);
	result.phoneEnabled = json[u"phoneEnabled"_q].toBool(true);
	result.starsEnabled = json[u"starsEnabled"_q].toBool(true);
	result.premium = json[u"premium"_q].toBool(true);
	result.phone = json[u"phone"_q].toString(result.phone);
	result.stars = std::clamp(
		json[u"stars"_q].toString(QString::number(result.stars)).toLongLong(),
		0LL,
		999999999999LL);
	result.statusGift = json[u"statusGift"_q].toString();
	for (const auto &entry : json[u"gifts"_q].toArray()) {
		if (result.gifts.size() == kVisualGiftLimit) {
			break;
		}
		const auto object = entry.toObject();
		auto gift = VisualGift{
			.key = object[u"key"_q].toString(),
			.title = object[u"title"_q].toString(),
			.number = std::max(object[u"number"_q].toInt(1), 1),
			.source = LoadBytes(object[u"source"_q]),
		};
		for (const auto &attribute : object[u"attributes"_q].toArray()) {
			gift.attributes.push_back(LoadBytes(attribute));
		}
		if (!gift.key.isEmpty() && !gift.source.isEmpty()) {
			result.gifts.push_back(std::move(gift));
		}
	}
	return result;
}

void WriteVisualOptions(
		not_null<Main::Session*> session,
		const VisualOptions &options) {
	auto gifts = QJsonArray();
	for (const auto &gift : options.gifts) {
		auto attributes = QJsonArray();
		for (const auto &attribute : gift.attributes) {
			attributes.push_back(StoreBytes(attribute));
		}
		gifts.push_back(QJsonObject{
			{ u"key"_q, gift.key },
			{ u"title"_q, gift.title },
			{ u"number"_q, gift.number },
			{ u"source"_q, StoreBytes(gift.source) },
			{ u"attributes"_q, attributes },
		});
	}
	const auto json = QJsonObject{
		{ u"enabled"_q, options.enabled },
		{ u"phoneEnabled"_q, options.phoneEnabled },
		{ u"starsEnabled"_q, options.starsEnabled },
		{ u"premium"_q, options.premium },
		{ u"phone"_q, options.phone },
		{ u"stars"_q, QString::number(options.stars) },
		{ u"statusGift"_q, options.statusGift },
		{ u"gifts"_q, gifts },
	};
	Core::App().settings().writePref<QByteArray>(
		Key(session),
		QJsonDocument(json).toJson(QJsonDocument::Compact));
	Changes().fire_copy(session->uniqueId());
}

void ResetVisualOptions(not_null<Main::Session*> session) {
	Core::App().settings().clearPref(Key(session));
	Changes().fire_copy(session->uniqueId());
}

rpl::producer<> VisualChanges(not_null<Main::Session*> session) {
	return Changes().events() | rpl::filter([id = session->uniqueId()](uint64 v) {
		return id == v;
	}) | rpl::to_empty;
}

rpl::producer<VisualOptions> VisualOptionsValue(
		not_null<Main::Session*> session) {
	return rpl::single(rpl::empty) | rpl::then(
		VisualChanges(session)
	) | rpl::map([=] { return ReadVisualOptions(session); });
}

rpl::producer<CreditsAmount> VisualStarsValue(
		not_null<Main::Session*> session) {
	return rpl::combine(
		session->credits().balanceValue(),
		VisualOptionsValue(session)
	) | rpl::map([](CreditsAmount real, const VisualOptions &options) {
		return options.enabled && options.starsEnabled
			? CreditsAmount(options.stars)
			: real;
	}) | rpl::distinct_until_changed();
}

QByteArray VisualGiftSource(const MTPStarGift &gift) {
	return Encode(gift);
}

QByteArray VisualAttributeSource(const MTPStarGiftAttribute &value) {
	return Encode(value);
}

std::optional<Data::StarGift> VisualGiftData(
		not_null<Main::Session*> session,
		const VisualGift &gift) {
	const auto source = Decode<MTPStarGift>(gift.source);
	if (!source) {
		return std::nullopt;
	}
	auto result = Api::FromTL(session, *source);
	if (!result || !result->unique) {
		return std::nullopt;
	}
	auto &unique = *result->unique;
	unique.title = gift.title;
	unique.number = gift.number;
	unique.ownerId = 0;
	unique.ownerName = QString();
	unique.ownerAddress = QString();
	unique.giftAddress = QString();
	unique.slug = QString();
	unique.starsForResale = -1;
	unique.nanoTonForResale = -1;
	unique.starsForTransfer = -1;
	unique.starsMinOffer = -1;
	unique.onchainSale = false;
	unique.fixedSale = false;
	unique.mySale = false;
	unique.exportAt = 0;
	unique.canTransferAt = 0;
	unique.canResellAt = 0;
	unique.canCraftAt = 0;
	for (const auto &bytes : gift.attributes) {
		const auto attribute = Decode<MTPStarGiftAttribute>(bytes);
		if (!attribute) {
			continue;
		}
		attribute->match([&](const MTPDstarGiftAttributeModel &data) {
			unique.model = Api::FromTL(session, data);
		}, [&](const MTPDstarGiftAttributePattern &data) {
			unique.pattern = Api::FromTL(session, data);
		}, [&](const MTPDstarGiftAttributeBackdrop &data) {
			unique.backdrop = Api::FromTL(data);
		}, [](const auto &) {});
	}
	result->document = unique.model.document;
	return result;
}

EmojiStatusId VisualStatus(
		not_null<Main::Session*> session,
		const VisualOptions &options) {
	if (!options.enabled || options.statusGift.isEmpty()) {
		return {};
	}
	for (const auto &entry : options.gifts) {
		if (entry.key != options.statusGift) {
			continue;
		}
		if (const auto gift = VisualGiftData(session, entry)) {
			const auto &unique = *gift->unique;
			return { .collectible = std::make_shared<Data::EmojiStatusCollectible>(
				Data::EmojiStatusCollectible{
					.id = unique.id,
					.documentId = unique.model.document->id,
					.title = unique.title,
					.patternDocumentId = unique.pattern.document->id,
					.centerColor = unique.backdrop.centerColor,
					.edgeColor = unique.backdrop.edgeColor,
					.patternColor = unique.backdrop.patternColor,
					.textColor = unique.backdrop.textColor,
				}) };
		}
	}
	return {};
}

}
