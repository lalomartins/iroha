module;

#include <functional>

export module clockwork.qt;

import clockwork.ui;

extern "C++" {
class QWidget;
class QVBoxLayout;
}

export namespace clockwork::qt {

// The window must outlive its host and have no layout when the host is created.
class Host {
public:
    explicit Host(QWidget& window);
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    void set_root(const ui::Component& component);

private:
    QVBoxLayout* layout_;
    std::function<void()> refresh_;
};

}
