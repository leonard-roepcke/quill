#pragma once

#include <QObject>

class ThemeTests : public QObject {
    Q_OBJECT
private slots:
    void cleanup();
    void tokens_default_to_dark();
    void tokens_follow_light_scheme();
    void accent_text_token_resolves();
    void outfit_fonts_load_with_three_weights();
};
