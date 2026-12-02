#include <gtest/gtest.h>

#include "nova/designsystem/NovaTheme.h"

TEST(NovaThemeGTest, AccentColorRejectsInvalidColor) {
    nova::designsystem::NovaTheme theme(nullptr);
    const QColor initial = theme.accentColor();
    theme.setAccentColor(QColor());
    EXPECT_EQ(theme.accentColor(), initial);

    const QColor custom(QStringLiteral("#6366F1"));
    theme.setAccentColor(custom);
    EXPECT_EQ(theme.accentColor(), custom);
}
