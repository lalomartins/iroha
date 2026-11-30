// GCC 15 needs these headers visible when instantiating imported templates.
#include <any>
#include <functional>
#include <string>
#include <vector>
#include <QtWidgets>

import clockwork.ui.gallery;

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    [[maybe_unused]] auto gallery = clockwork::ui::gallery();

    QWidget window;
    window.resize(320, 240);
    window.show();
    window.setWindowTitle(QApplication::translate("toplevel", "Demo"));

    QPushButton *button = new QPushButton(QApplication::translate("childwidget", "Hello, World"), &window);
    button->move(100, 100);
    button->show();

    return app.exec();
}
