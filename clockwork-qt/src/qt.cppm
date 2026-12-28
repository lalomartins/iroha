module;

#include <functional>
#include <memory>
#include <optional>

export module clockwork.qt;

import clockwork.ui;

extern "C++" {
class QWidget;
class QVBoxLayout;
class QObject;
}

export namespace clockwork::qt {

// The window must outlive its host and have no layout when the host is created.
class Host {
public:
    explicit Host(QWidget& window, std::optional<iroha::LocaleConfig> locale = {});
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    void set_root(const ui::Component& component);
    void set_root(iroha::Entity entity);

private:
    QVBoxLayout* layout_;
    std::function<void()> refresh_;
    std::shared_ptr<void> lifetime_;
    std::unique_ptr<QObject> input_router_;
    iroha::Entity root_ = iroha::Entity::None;
    iroha::ObserverId observer_ = 0;
    bool owns_root_ = false;
    std::optional<iroha::LocaleConfig> locale_;
};

}
