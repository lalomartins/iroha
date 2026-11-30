#include <iostream>
#include <QtWidgets>

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    QWidget window;
    window.resize(320, 240);
    window.show();
    window.setWindowTitle(QApplication::translate("toplevel", "Demo"));

    QPushButton *button = new QPushButton(QApplication::translate("childwidget", "Hello, World"), &window);
    button->move(100, 100);
    button->show();

    return app.exec();
}
