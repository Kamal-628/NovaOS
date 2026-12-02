#include <QtTest>

#include "nova/designsystem/NovaTheme.h"

class DesignSystemTest : public QObject {
    Q_OBJECT

private slots:
    void togglesDarkAndLightModes() {
        nova::designsystem::NovaTheme theme(nullptr);
        QVERIFY(theme.darkMode());
        const QColor darkBg = theme.backgroundPrimary();

        theme.toggleTheme();
        QVERIFY(!theme.darkMode());
        QVERIFY(theme.backgroundPrimary() != darkBg);
    }

    void clampsGlassOpacity() {
        nova::designsystem::NovaTheme theme(nullptr);
        theme.setGlassOpacity(0.10);
        QCOMPARE(theme.glassOpacity(), 0.35);

        theme.setGlassOpacity(1.50);
        QCOMPARE(theme.glassOpacity(), 0.96);
    }

    void supportsReducedMotionAndUiScale() {
        nova::designsystem::NovaTheme theme(nullptr);
        QVERIFY(!theme.reducedMotion());
        QVERIFY(theme.animationFast() > 0);

        theme.setReducedMotion(true);
        QCOMPARE(theme.animationFast(), 0);
        QCOMPARE(theme.animationNormal(), 0);

        theme.setUiScale(0.20);
        QCOMPARE(theme.uiScale(), 0.85);
        theme.setUiScale(2.50);
        QCOMPARE(theme.uiScale(), 1.40);
        QCOMPARE(theme.scaled(100), 140);
    }
};

QTEST_MAIN(DesignSystemTest)
#include "tst_design_system.moc"
