/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "app/Logging.h"
#include "system/SingleInstance.h"

#include <QLoggingCategory>
#include <QScopeGuard>
#include <QTest>

#ifdef SWIFTIFY_HAS_SOLOIST
Q_DECLARE_LOGGING_CATEGORY(lcSoloist)
#endif

using namespace swiftify;

class LoggingTest : public QObject {
    Q_OBJECT

private slots:
    void truthyEnvValues_data()
    {
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<bool>("expected");

        QTest::newRow("empty") << QByteArray("") << false;
        QTest::newRow("spaces") << QByteArray("   ") << false;
        QTest::newRow("zero") << QByteArray("0") << false;
        QTest::newRow("false-lower") << QByteArray("false") << false;
        QTest::newRow("false-upper") << QByteArray("FALSE") << false;
        QTest::newRow("no") << QByteArray("no") << false;
        QTest::newRow("off-padded") << QByteArray("  OFF ") << false;

        QTest::newRow("one") << QByteArray("1") << true;
        QTest::newRow("one-padded") << QByteArray(" 1 ") << true;
        QTest::newRow("true") << QByteArray("true") << true;
        QTest::newRow("yes") << QByteArray("yes") << true;
        QTest::newRow("on") << QByteArray("on") << true;
        QTest::newRow("custom-token") << QByteArray("debug") << true;
    }

    void truthyEnvValues()
    {
        QFETCH(QByteArray, value);
        QFETCH(bool, expected);
        QCOMPARE(logging::isTruthyEnvValue(value), expected);
    }

    void detectsLogCliFlag()
    {
        QVERIFY(!logging::hasLogArgument(0, nullptr));

        const char *noArgs[] = {"swiftify"};
        QVERIFY(!logging::hasLogArgument(1, noArgs));

        const char *argv0Only[] = {"--log"};
        QVERIFY(!logging::hasLogArgument(1, argv0Only));

        const char *otherFlags[] = {"swiftify", "--immersive", "--play-pause"};
        QVERIFY(!logging::hasLogArgument(3, otherFlags));

        const char *logOnly[] = {"swiftify", "--log"};
        QVERIFY(logging::hasLogArgument(2, logOnly));

        const char *combined[] = {"swiftify", "--immersive", "--log", "--stats"};
        QVERIFY(logging::hasLogArgument(4, combined));
    }

    void singleInstanceIgnoresLogFlag()
    {
        QCOMPARE(SingleInstance::commandFrom({QStringLiteral("swiftify"), QStringLiteral("--log")}),
                 QStringLiteral("raise"));
        QCOMPARE(SingleInstance::commandFrom({QStringLiteral("swiftify"), QStringLiteral("--log"), QStringLiteral("--immersive")}),
                 QStringLiteral("immersive"));
        QCOMPARE(SingleInstance::commandFrom({QStringLiteral("swiftify"), QStringLiteral("--play-pause"), QStringLiteral("--log")}),
                 QStringLiteral("play-pause"));
    }

#ifdef SWIFTIFY_HAS_SOLOIST
    void soloistDebugMutedByDefaultAndEnabledByLoggingRules()
    {
        const bool hadRules = qEnvironmentVariableIsSet("QT_LOGGING_RULES");
        const QByteArray previousRules = qgetenv("QT_LOGGING_RULES");
        const auto restore = qScopeGuard([&] {
            if (hadRules) {
                qputenv("QT_LOGGING_RULES", previousRules);
            } else {
                qunsetenv("QT_LOGGING_RULES");
            }
            QLoggingCategory::setFilterRules({});
        });

        // Without QT_LOGGING_RULES / --log, Soloist debug output stays muted so
        // daemon stdout/stderr doesn't spam journalctl.
        QVERIFY(!lcSoloist().isDebugEnabled());
        QVERIFY(lcSoloist().isInfoEnabled());

        qunsetenv("QT_LOGGING_RULES");
        logging::applyEnvironmentVariables();
        QLoggingCategory::setFilterRules(QString::fromUtf8(qgetenv("QT_LOGGING_RULES")));
        QVERIFY(lcSoloist().isDebugEnabled());
    }
#endif
};

QTEST_GUILESS_MAIN(LoggingTest)
#include "tst_logging.moc"
