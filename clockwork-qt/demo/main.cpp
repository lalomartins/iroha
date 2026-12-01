// GCC 15 needs these headers visible when instantiating imported templates.
#include <any>
#include <functional>
#include <string>
#include <vector>
#include <QtWidgets>

import clockwork.ui;
import clockwork.ui.gallery;
import clockwork.ui.demo.counter;
import clockwork.qt;

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    QWidget window;
    window.resize(1024, 720);
    window.setWindowTitle(QApplication::translate("toplevel", "Demo"));

    auto shared = std::make_shared<clockwork::ui::State<clockwork::ui::gallery::GalleryState>>(clockwork::ui::gallery::GalleryState{});

    auto host = clockwork::qt::Host{window};
    host.set_root(clockwork::ui::Column{.children = {
        clockwork::ui::gallery::Gallery().with(shared),
        clockwork::ui::Separator{},
        clockwork::ui::demo::CounterDemo(),
    }});
    window.show();

    return app.exec();
}
