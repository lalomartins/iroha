#include <any>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

import clockwork.ui;
import clockwork.qt;

namespace {

using namespace clockwork::ui;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void verify_native_interactions() {
    auto root = Node{Row{.children = {
        Button{.text = "Action"},
        Slider{.value = 0.25f}
    }}}.create();
    auto children = iroha::get<iroha::Children>(root)->entities;
    auto button = children[0];
    auto slider = children[1];
    int clicks = 0;
    int changes = 0;
    float proposed = 0.0f;

    iroha::listen<Clicked>(root, [&](const iroha::Event<Clicked>& event) {
        check(event.emitter == button && event.receiver == root, "Wrong native click route");
        ++clicks;
    });
    iroha::listen<InputChanged<float>>(root, [&](const iroha::Event<InputChanged<float>>& event) {
        check(event.emitter == slider && event.receiver == root, "Wrong native slider route");
        proposed = event.data->value;
        ++changes;
    });

    {
        QWidget window;
        clockwork::qt::Host host(window);
        host.set_root(root);
        auto* native_button = window.findChild<QPushButton*>();
        auto* native_slider = window.findChild<QSlider*>();
        check(native_button && native_slider, "Native controls missing");

        native_button->click();
        check(clicks == 1, "Native button without DSL callback did not emit");

        native_slider->setValue(750);
        check(changes == 1 && proposed == 0.75f && native_slider->value() == 250,
              "Unhandled slider input did not emit and restore its controlled value");

        iroha::listen<InputChanged<float>>(root, [slider](const iroha::Event<InputChanged<float>>& event) {
            iroha::update<Slider>(slider, [value = event.data->value](Slider& state) { state.set(value); });
        });
        native_slider->setValue(500);
        check(changes == 2 && proposed == 0.5f && native_slider->value() == 500,
              "Native input listener did not update the slider or caused feedback");
    }

    iroha::destroy_tree(root);
}

}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    try {
        verify_native_interactions();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
