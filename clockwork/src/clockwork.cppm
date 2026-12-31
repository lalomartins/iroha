export module clockwork;

export import clockwork.ui;

export namespace clockwork {

void init_module() {
    iroha::initialize_module<&ui::init_module>();
}

}
