#include <QtTest>

#include "nova/designsystem/NovaTheme.h"

class DesignSystemTest : public QObject {
    Q_OBJECT

private slots:
    void togglesDarkAndLightModes() {
        nova::designsystem::NovaTheme theme;
        QVERIFY(theme.darkMode());
        const QColor darkBg = theme.backgroundPrimary();

        theme.toggleTheme();
        QVERIFY(!theme.darkMode());
        QVERIFY(theme.backgroundPrimary() != darkBg);
    }

    void clampsGlassOpacity() {
        nova::designsystem::NovaTheme theme;
        theme.setGlassOpacity(0.10);
        QCOMPARE(theme.glassOpacity(), 0.35);

        theme.setGlassOpacity(1.50);
        QCOMPARE(theme.glassOpacity(), 0.96);
    }
};

QTEST_MAIN(DesignSystemTest)
#include "tst_design_system.moc"
