// GCC 15 needs these headers visible when instantiating imported templates.
#include <any>
#include <functional>
#include <string>
#include <vector>
#include <QtWidgets>

import clockwork.ui;
import clockwork.ui.gallery;
import clockwork.qt;

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    QWidget window;
    window.resize(1024, 720);
    window.setWindowTitle(QApplication::translate("toplevel", "Demo"));

    auto gallery = clockwork::ui::gallery();
    auto host = clockwork::qt::Host{window};
    host.set_root(gallery);
    window.show();

    return app.exec();
}
