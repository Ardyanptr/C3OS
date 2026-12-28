// App entry points (referenced by system16/app.cpp appTable)

void runSettings() {
    setting.begin();
    setting.run();
}

void non_set() {}

void runGameClient_SWT() {
    GameClient* client = new (std::nothrow) GameClient(BUTTON_UP, BUTTON_DOWN, BUTTON_ACTION, BUTTON_OK);
    if (!client) return;

    client->begin();
    client->runGame();

    delete client;
}

void runGameClient_SVC() {
    GameClient_svc client(BUTTON_UP, BUTTON_DOWN, BUTTON_ACTION, BUTTON_OK);

    client.begin();
    client.runGame();
}

void runGameClient_DOOM() {
    GameClient_Doom client(BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION);

    client.begin();
    client.runGame();
}
