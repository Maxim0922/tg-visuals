#pragma once

#include "base/object_ptr.h"
#include "ui/rp_widget.h"

namespace Main {
class Session;
}

namespace Window {
class SessionController;
}

namespace Ui {
class VerticalLayout;
}

namespace Info::PeerGifts {

void AddVisualGifts(
	not_null<Ui::VerticalLayout*> parent,
	not_null<Window::SessionController*> controller);
[[nodiscard]] object_ptr<Ui::RpWidget> MakeVisualGiftGallery(
	not_null<QWidget*> parent,
	not_null<Main::Session*> session,
	bool editor,
	Fn<void(QString)> chosen);
void ShowVisualGift(
	not_null<Window::SessionController*> controller,
	const QString &key);

}
