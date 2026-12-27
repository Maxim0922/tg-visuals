#include "settings/sections/settings_visual.h"

#include "api/api_premium.h"
#include "data/data_user.h"
#include "info/peer_gifts/info_peer_gifts_visual.h"
#include "info/profile/info_profile_visual.h"
#include "info/stories/info_stories_widget.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QUuid>
#include <QtCore/QUrl>

namespace Settings {
namespace {

using namespace Info::Profile;

constexpr auto kDigits = Qt::ImhDigitsOnly | Qt::ImhNoPredictiveText;

class Visual final : public Section<Visual> {
public:
	Visual(QWidget *parent, not_null<Window::SessionController*> controller);
	rpl::producer<QString> title() override;

};

void TextBox(
		not_null<Ui::GenericBox*> box,
		rpl::producer<QString> title,
		QString value,
		Qt::InputMethodHints hints,
		Fn<bool(QString)> save) {
	box->setTitle(std::move(title));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		rpl::single(QString()),
		value));
	field->setInputMethodHints(hints);
	const auto submit = [=] {
		if (save(field->getLastText().trimmed())) {
			box->closeBox();
		} else {
			field->showError();
		}
	};
	box->setFocusCallback([=] { field->setFocus(); });
	field->submits() | rpl::on_next(submit, box->lifetime());
	box->addButton(tr::lng_settings_save(), submit);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void AddToggle(
		not_null<Ui::VerticalLayout*> content,
		not_null<Main::Session*> session,
		rpl::producer<QString> title,
		bool VisualOptions::*member) {
	const auto button = AddButtonWithIcon(
		content,
		std::move(title),
		st::settingsButtonNoIcon);
	button->toggleOn(VisualOptionsValue(session) | rpl::map([=](
			const VisualOptions &options) {
		return options.*member;
	}))->toggledChanges() | rpl::on_next([=](bool enabled) {
		auto options = ReadVisualOptions(session);
		if (options.*member != enabled) {
			options.*member = enabled;
			WriteVisualOptions(session, options);
		}
	}, button->lifetime());
}

QString AttributeName(const MTPStarGiftAttribute &attribute) {
	return attribute.match([](const MTPDstarGiftAttributeModel &data) {
		return qs(data.vname());
	}, [](const MTPDstarGiftAttributePattern &data) {
		return qs(data.vname());
	}, [](const MTPDstarGiftAttributeBackdrop &data) {
		return qs(data.vname());
	}, [](const auto &) { return QString(); });
}

void GiftEditor(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> controller,
	VisualGift gift,
	bool adding);

void DuplicateGift(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		VisualGift gift) {
	TextBox(box, tr::lng_visual_copies(), u"10"_q, kDigits, [=](QString text) {
		auto ok = false;
		const auto count = text.toInt(&ok);
		auto options = ReadVisualOptions(session);
		if (!ok || count < 1
			|| count > kVisualGiftLimit - int(options.gifts.size())
			|| gift.number > std::numeric_limits<int>::max() - count) {
			return false;
		}
		for (auto i = 1; i <= count; ++i) {
			auto copy = gift;
			copy.key = QUuid::createUuid().toString(QUuid::WithoutBraces);
			copy.number += i;
			options.gifts.push_back(std::move(copy));
		}
		WriteVisualOptions(session, options);
		return true;
	});
}

void GiftEditor(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		VisualGift gift,
		bool adding) {
	const auto session = &controller->session();
	const auto original = VisualGiftData(session, gift);
	if (!original) {
		box->closeBox();
		return;
	}
	box->setTitle(tr::lng_visual_edit_gift());
	box->setWidth(st::boxWideWidth);
	struct State {
		VisualGift gift;
		std::vector<MTPStarGiftAttribute> attributes;
		rpl::event_stream<> changes;
		bool loading = true;
	};
	const auto state = box->lifetime().make_state<State>();
	state->gift = std::move(gift);
	const auto api = box->lifetime().make_state<MTP::Sender>(&session->mtp());
	const auto title = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_visual_gift_name(),
		state->gift.title));
	const auto number = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_visual_gift_number(),
		QString::number(state->gift.number)));
	number->setInputMethodHints(kDigits);
	const auto content = box->verticalLayout();
	for (const auto type : {
		mtpc_starGiftAttributeModel,
		mtpc_starGiftAttributeBackdrop,
		mtpc_starGiftAttributePattern,
	}) {
		const auto label = [=] {
			return (type == mtpc_starGiftAttributeModel)
				? tr::lng_visual_model()
				: (type == mtpc_starGiftAttributeBackdrop)
				? tr::lng_visual_backdrop()
				: tr::lng_visual_pattern();
		};
		auto value = rpl::single(rpl::empty) | rpl::then(
			state->changes.events()
		) | rpl::map([=] {
			const auto data = VisualGiftData(session, state->gift);
			if (!data) {
				return QString();
			}
			const auto &unique = *data->unique;
			return Data::UniqueGiftAttributeText(
				(type == mtpc_starGiftAttributeModel)
					? static_cast<const Data::UniqueGiftAttribute&>(unique.model)
					: (type == mtpc_starGiftAttributeBackdrop)
					? static_cast<const Data::UniqueGiftAttribute&>(unique.backdrop)
					: static_cast<const Data::UniqueGiftAttribute&>(unique.pattern));
		});
		AddButtonWithLabel(
			content,
			label(),
			std::move(value),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			if (state->loading) {
				box->uiShow()->showToast(tr::lng_visual_loading(tr::now));
				return;
			}
			auto choices = std::vector<MTPStarGiftAttribute>();
			auto names = std::vector<QString>();
			for (const auto &attribute : state->attributes) {
				if (attribute.type() == type) {
					choices.push_back(attribute);
					names.push_back(AttributeName(attribute));
				}
			}
			if (choices.empty()) {
				box->uiShow()->showToast(tr::lng_visual_no_variants(tr::now));
				return;
			}
			box->uiShow()->show(Box(SingleChoiceBox, SingleChoiceBoxArgs{
				.title = label(),
				.options = names,
				.initialSelection = -1,
				.callback = crl::guard(box, [=](int index) {
					const auto bytes = VisualAttributeSource(choices[index]);
					const auto slot = (type == mtpc_starGiftAttributeModel)
						? 0 : (type == mtpc_starGiftAttributeBackdrop) ? 1 : 2;
					state->gift.attributes.resize(3);
					state->gift.attributes[slot] = bytes;
					state->changes.fire({});
				}),
			}));
		});
	}
	api->request(MTPpayments_GetStarGiftUpgradeAttributes(
		MTP_long(original->unique->initialGiftId)
	)).done([=](const MTPpayments_StarGiftUpgradeAttributes &result) {
		state->loading = false;
		for (const auto &attribute : result.data().vattributes().v) {
			state->attributes.push_back(attribute);
		}
	}).fail([=](const MTP::Error &error) {
		state->loading = false;
		if (!MTP::IgnoreError(error)) {
			box->uiShow()->showToast(error.type());
		}
	}).send();
	if (!adding) {
		AddButtonWithIcon(
			content,
			tr::lng_visual_duplicate(),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			box->uiShow()->show(Box(DuplicateGift, session, state->gift));
		});
		AddButtonWithIcon(
			content,
			tr::lng_visual_remove(),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			auto options = ReadVisualOptions(session);
			std::erase_if(options.gifts, [=](const VisualGift &entry) {
				return entry.key == state->gift.key;
			});
			if (options.statusGift == state->gift.key) {
				options.statusGift.clear();
			}
			WriteVisualOptions(session, options);
			box->closeBox();
		});
	}
	box->addButton(tr::lng_settings_save(), [=] {
		auto ok = false;
		const auto serial = number->getLastText().toInt(&ok);
		if (!ok || serial < 1) {
			number->showError();
			return;
		}
		const auto name = title->getLastText().trimmed();
		if (name.isEmpty() || name.size() > 128) {
			title->showError();
			return;
		}
		auto options = ReadVisualOptions(session);
		state->gift.title = name;
		state->gift.number = serial;
		if (adding) {
			if (options.gifts.size() >= kVisualGiftLimit) {
				box->uiShow()->showToast(tr::lng_visual_limit(tr::now));
				return;
			}
			options.gifts.push_back(state->gift);
		} else {
			for (auto &entry : options.gifts) {
				if (entry.key == state->gift.key) {
					entry = state->gift;
					break;
				}
			}
		}
		WriteVisualOptions(session, options);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void ImportGiftBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setTitle(tr::lng_visual_add_gift());
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_visual_gift_link()));
	field->setInputMethodHints(Qt::ImhUrlCharactersOnly
		| Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		tr::lng_visual_import_about(),
		st::defaultFlatLabel));
	const auto session = &controller->session();
	struct State {
		bool loading = false;
	};
	const auto state = box->lifetime().make_state<State>();
	const auto api = box->lifetime().make_state<MTP::Sender>(&session->mtp());
	const auto submit = [=] {
		if (state->loading) {
			return;
		}
		auto slug = field->getLastText().trimmed();
		if (slug.contains('/')) {
			const auto url = QUrl::fromUserInput(slug);
			if (url.host().compare(u"t.me"_q, Qt::CaseInsensitive)
				|| !url.path().startsWith(u"/nft/"_q)) {
				field->showError();
				return;
			}
			slug = url.path().mid(5);
		}
		static const auto pattern = QRegularExpression(
			u"^[A-Za-z0-9]+-[1-9][0-9]*$"_q);
		if (!pattern.match(slug).hasMatch()) {
			field->showError();
			return;
		}
		state->loading = true;
		api->request(MTPpayments_GetUniqueStarGift(
			MTP_string(slug)
		)).done([=](const MTPpayments_UniqueStarGift &result) {
			state->loading = false;
			const auto &source = result.data().vgift();
			const auto gift = Api::FromTL(session, source);
			if (!gift || !gift->unique) {
				field->showError();
				return;
			}
			auto entry = VisualGift{
				.key = QUuid::createUuid().toString(QUuid::WithoutBraces),
				.title = gift->unique->title,
				.number = gift->unique->number,
				.source = VisualGiftSource(source),
			};
			box->closeBox();
			controller->show(Box(GiftEditor, controller, std::move(entry), true));
		}).fail([=](const MTP::Error &error) {
			state->loading = false;
			if (!MTP::IgnoreError(error)) {
				box->uiShow()->showToast(error.type());
			}
		}).send();
	};
	field->submits() | rpl::on_next(submit, box->lifetime());
	box->setFocusCallback([=] { field->setFocus(); });
	box->addButton(tr::lng_visual_load(), submit);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void ChooseStatus(not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	const auto options = ReadVisualOptions(session);
	auto names = std::vector<QString>{ tr::lng_visual_original_status(tr::now) };
	auto selected = 0;
	for (const auto &gift : options.gifts) {
		names.push_back(Data::UniqueGiftName(gift.title, gift.number));
		if (gift.key == options.statusGift) {
			selected = int(names.size()) - 1;
		}
	}
	controller->show(Box(SingleChoiceBox, SingleChoiceBoxArgs{
		.title = tr::lng_visual_status(),
		.options = names,
		.initialSelection = selected,
		.callback = [=](int index) {
			auto current = ReadVisualOptions(session);
			current.statusGift = index ? options.gifts[index - 1].key : QString();
			WriteVisualOptions(session, current);
		},
	}));
}

Visual::Visual(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto session = &controller->session();
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	Ui::AddSkip(content);
	AddToggle(
		content,
		session,
		tr::lng_visual_enabled(),
		&VisualOptions::enabled);
	Ui::AddDividerText(content, tr::lng_visual_local_only());
	AddToggle(
		content,
		session,
		tr::lng_visual_phone_enabled(),
		&VisualOptions::phoneEnabled);
	AddButtonWithLabel(
		content,
		tr::lng_visual_phone(),
		VisualOptionsValue(session) | rpl::map([](const VisualOptions &options) {
			return options.phone;
		}),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		controller->show(Box(TextBox,
			tr::lng_visual_phone(),
			ReadVisualOptions(session).phone,
			Qt::InputMethodHints(Qt::ImhDialableCharactersOnly
				| Qt::ImhNoPredictiveText),
			[=](QString phone) {
				static const auto valid = QRegularExpression(u"^\\+[0-9]{3,15}$"_q);
				if (!valid.match(phone).hasMatch()) {
					return false;
				}
				auto options = ReadVisualOptions(session);
				options.phone = phone;
				WriteVisualOptions(session, options);
				return true;
			}));
	});
	AddToggle(
		content,
		session,
		tr::lng_visual_stars_enabled(),
		&VisualOptions::starsEnabled);
	AddButtonWithLabel(
		content,
		tr::lng_visual_stars(),
		VisualOptionsValue(session) | rpl::map([](const VisualOptions &options) {
			return QString::number(options.stars);
		}),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		controller->show(Box(TextBox,
			tr::lng_visual_stars(),
			QString::number(ReadVisualOptions(session).stars),
			Qt::InputMethodHints(kDigits),
			[=](QString text) {
				auto ok = false;
				const auto stars = text.toLongLong(&ok);
				if (!ok || stars < 0 || stars > 999999999999LL) {
					return false;
				}
				auto options = ReadVisualOptions(session);
				options.stars = stars;
				WriteVisualOptions(session, options);
				return true;
			}));
	});
	AddToggle(
		content,
		session,
		tr::lng_visual_premium(),
		&VisualOptions::premium);
	AddButtonWithLabel(
		content,
		tr::lng_visual_status(),
		VisualOptionsValue(session) | rpl::map([](const VisualOptions &options) {
			for (const auto &gift : options.gifts) {
				if (gift.key == options.statusGift) {
					return Data::UniqueGiftName(gift.title, gift.number);
				}
			}
			return QString();
		}),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] { ChooseStatus(controller); });
	Ui::AddSubsectionTitle(content, tr::lng_visual_gifts());
	AddButtonWithIcon(
		content,
		tr::lng_visual_add_gift(),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		if (ReadVisualOptions(session).gifts.size() >= kVisualGiftLimit) {
			controller->showToast(tr::lng_visual_limit(tr::now));
			return;
		}
		controller->show(Box(ImportGiftBox, controller));
	});
	content->add(Info::PeerGifts::MakeVisualGiftGallery(
		content,
		session,
		true,
		[=](QString key) {
			for (const auto &gift : ReadVisualOptions(session).gifts) {
				if (gift.key == key) {
					controller->show(Box(GiftEditor, controller, gift, false));
					break;
				}
			}
		}));
	AddButtonWithIcon(
		content,
		tr::lng_visual_preview(),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		controller->showSection(Info::Stories::MakeMyProfile(session->user()));
	});
	AddButtonWithIcon(
		content,
		tr::lng_visual_reset(),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		controller->show(Ui::MakeConfirmBox({
			.text = tr::lng_visual_reset_confirm(),
			.confirmed = [=](Fn<void()> close) {
				ResetVisualOptions(session);
				close();
			},
		}));
	});
	Ui::AddSkip(content);
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> Visual::title() {
	return tr::lng_visual_title();
}

}

Type VisualId() {
	return Visual::Id();
}

}
