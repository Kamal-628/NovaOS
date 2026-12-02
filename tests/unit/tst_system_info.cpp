#include <QtTest>

#include "SystemInfoProvider.h"

class SystemInfoTest : public QObject {
    Q_OBJECT

private slots:
    void parsesOsReleasePrettyName() {
        const QString sample = QStringLiteral(
            "NAME=\"Fedora Linux\"\n"
            "PRETTY_NAME=\"Fedora Linux 45 (Workstation Edition)\"\n"
            "VERSION_ID=45\n");

        QCOMPARE(nova::settings::SystemInfoProvider::parseOsPrettyName(sample),
                 QStringLiteral("Fedora Linux 45 (Workstation Edition)"));
    }

    void fallsBackWhenPrettyNameMissing() {
        QCOMPARE(nova::settings::SystemInfoProvider::parseOsPrettyName(QStringLiteral("ID=nova\n")),
                 QStringLiteral("Linux"));
    }
};

QTEST_MAIN(SystemInfoTest)
#include "tst_system_info.moc"
