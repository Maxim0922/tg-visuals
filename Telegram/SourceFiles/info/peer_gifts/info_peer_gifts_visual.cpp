#include "info/peer_gifts/info_peer_gifts_visual.h"

#include "info/peer_gifts/info_peer_gifts_common.h"
#include "info/profile/info_profile_visual.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_credits.h"
#include "styles/style_layers.h"

namespace Info::PeerGifts {
namespace {

class VisualGallery final : public Ui::RpWidget {
public:
	VisualGallery(
		QWidget *parent,
		not_null<Main::Session*> session,
		bool editor,
		Fn<void(QString)> chosen);

private:
	void refresh();
	int resizeGetHeight(int width) override;

	const not_null<Main::Session*> _session;
	const bool _editor = false;
	Fn<void(QString)> _chosen;
	Delegate _delegate;
	std::vector<std::unique_ptr<GiftButton>> _buttons;

};

VisualGallery::VisualGallery(
	QWidget *parent,
	not_null<Main::Session*> session,
	bool editor,
	Fn<void(QString)> chosen)
: RpWidget(parent)
, _session(session)
, _editor(editor)
, _chosen(std::move(chosen))
, _delegate(session, GiftButtonMode::Minimal) {
	Profile::VisualChanges(session) | rpl::on_next([=] {
		crl::on_main(this, [=] { refresh(); });
	}, lifetime());
	refresh();
}

void VisualGallery::refresh() {
	_buttons.clear();
	const auto options = Profile::ReadVisualOptions(_session);
	if (options.enabled || _editor) {
		for (const auto &entry : options.gifts) {
			const auto gift = Profile::VisualGiftData(_session, entry);
			if (!gift) {
				continue;
			}
			auto button = std::make_unique<GiftButton>(this, &_delegate);
			button->setDescriptor(GiftTypeStars{
				.info = *gift,
				.mine = true,
			}, GiftButtonMode::Minimal);
			button->setAccessibleName(Data::UniqueGiftName(*gift->unique));
			button->setClickedCallback([=, key = entry.key] { _chosen(key); });
			button->show();
			_buttons.push_back(std::move(button));
		}
	}
	resizeToWidth(width());
}

int VisualGallery::resizeGetHeight(int width) {
	if (_buttons.empty()) {
		return 0;
	}
	const auto padding = st::giftBoxPadding;
	const auto skip = st::giftBoxGiftSkip;
	const auto single = _delegate.buttonSize();
	const auto available = std::max(width - padding.left() - padding.right(), 0);
	const auto columns = std::max(1, std::min(
		int(_buttons.size()),
		(available + skip.x()) / (single.width() + skip.x())));
	const auto cellWidth = std::min(
		std::max(0, (available + skip.x()) / columns - skip.x()),
		2 * single.width());
	for (auto i = 0; i != int(_buttons.size()); ++i) {
		_buttons[i]->setGeometry(QRect(
			padding.left() + (i % columns) * (cellWidth + skip.x()),
			padding.top() + (i / columns) * (single.height() + skip.y()),
			cellWidth,
			single.height()), _delegate.buttonExtend());
	}
	const auto rows = (int(_buttons.size()) + columns - 1) / columns;
	return padding.top() + rows * (single.height() + skip.y())
		- skip.y() + padding.bottom();
}

}

void AddVisualGifts(
		not_null<Ui::VerticalLayout*> parent,
		not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	const auto wrap = parent->add(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		parent,
		object_ptr<Ui::VerticalLayout>(parent)));
	const auto content = wrap->entity();
	Ui::AddSubsectionTitle(content, tr::lng_visual_gifts());
	content->add(MakeVisualGiftGallery(content, session, false, [=](QString key) {
		ShowVisualGift(controller, key);
	}));
	wrap->toggleOn(Profile::VisualOptionsValue(session) | rpl::map([](
			const Profile::VisualOptions &options) {
		return options.enabled && !options.gifts.empty();
	}));
	wrap->finishAnimating();
}

object_ptr<Ui::RpWidget> MakeVisualGiftGallery(
		not_null<QWidget*> parent,
		not_null<Main::Session*> session,
		bool editor,
		Fn<void(QString)> chosen) {
	return object_ptr<VisualGallery>(parent, session, editor, std::move(chosen));
}

void ShowVisualGift(
		not_null<Window::SessionController*> controller,
		const QString &key) {
	const auto options = Profile::ReadVisualOptions(&controller->session());
	for (const auto &entry : options.gifts) {
		if (entry.key != key) {
			continue;
		}
		const auto gift = Profile::VisualGiftData(&controller->session(), entry);
		if (!gift) {
			return;
		}
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(rpl::single(Data::UniqueGiftName(*gift->unique)));
			box->setWidth(st::boxWideWidth);
			const auto delegate = box->lifetime().make_state<Delegate>(
				&controller->session(),
				GiftButtonMode::Minimal);
			const auto wrap = box->addRow(object_ptr<Ui::RpWidget>(box));
			const auto button = Ui::CreateChild<GiftButton>(wrap, delegate);
			button->setDescriptor(GiftTypeStars{
				.info = *gift,
				.mine = true,
			}, GiftButtonMode::Minimal);
			button->setAttribute(Qt::WA_TransparentForMouseEvents);
			const auto size = delegate->buttonSize();
			wrap->resize(wrap->width(), size.height());
			wrap->widthValue() | rpl::on_next([=](int width) {
				button->setGeometry(QRect(
					QPoint((width - size.width()) / 2, 0),
					size), delegate->buttonExtend());
			}, wrap->lifetime());
			const auto &unique = *gift->unique;
			for (const auto &text : {
				Data::UniqueGiftAttributeText(unique.model),
				Data::UniqueGiftAttributeText(unique.backdrop),
				Data::UniqueGiftAttributeText(unique.pattern),
			}) {
				box->addRow(object_ptr<Ui::FlatLabel>(
					box,
					rpl::single(text),
					st::defaultFlatLabel));
			}
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_visual_local_only(),
				st::defaultFlatLabel));
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
		return;
	}
}

}
