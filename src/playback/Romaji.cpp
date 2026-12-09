#include "Romaji.h"

#include <QHash>
#include <QStringList>

#ifdef SWIFTIFY_HAS_MECAB
#include <mecab.h>
#include <memory>
#include <mutex>
#endif

namespace swiftify {

namespace {

bool isKanaOrKanji(QChar ch) {
    const ushort u = ch.unicode();
    return (u >= 0x3040 && u <= 0x309F)   // Hiragana
        || (u >= 0x30A0 && u <= 0x30FF)   // Katakana
        || (u >= 0x4E00 && u <= 0x9FFF);  // CJK Unified Ideographs
}

QString normalizeToKatakana(const QString &input) {
    QString out;
    out.reserve(input.size());
    for (QChar ch : input) {
        const ushort u = ch.unicode();
        if (u >= 0x3041 && u <= 0x3096) {
            out.append(QChar(u + 0x60));
        } else {
            out.append(ch);
        }
    }
    return out;
}

const QHash<QString, QString> &kanaTable() {
    static const QHash<QString, QString> table = {
        // Digraphs (Yoon & extended katakana)
        {"キャ", "kya"}, {"キュ", "kyu"}, {"キョ", "kyo"},
        {"シャ", "sha"}, {"シュ", "shu"}, {"ショ", "sho"},
        {"チャ", "cha"}, {"チュ", "chu"}, {"チョ", "cho"},
        {"ニャ", "nya"}, {"ニュ", "nyu"}, {"ニョ", "nyo"},
        {"ヒャ", "hya"}, {"ヒュ", "hyu"}, {"ヒョ", "hyo"},
        {"ミャ", "mya"}, {"ミュ", "myu"}, {"ミョ", "myo"},
        {"リャ", "rya"}, {"リュ", "ryu"}, {"リョ", "ryo"},
        {"ギャ", "gya"}, {"ギュ", "gyu"}, {"ギョ", "gyo"},
        {"ジャ", "ja"},  {"ジュ", "ju"},  {"ジョ", "jo"},
        {"ヂャ", "ja"},  {"ヂュ", "ju"},  {"ヂョ", "jo"},
        {"ビャ", "bya"}, {"ビュ", "byu"}, {"ビョ", "byo"},
        {"ピャ", "pya"}, {"ピュ", "pyu"}, {"ピョ", "pyo"},
        {"ファ", "fa"},  {"フィ", "fi"},  {"フェ", "fe"},  {"フォ", "fo"},
        {"ウィ", "wi"},  {"ウェ", "we"},  {"ウォ", "wo"},
        {"ヴァ", "va"},  {"ヴィ", "vi"},  {"ヴ", "vu"},    {"ヴェ", "ve"}, {"ヴォ", "vo"},
        {"ティ", "ti"},  {"ディ", "di"},  {"トゥ", "tu"},  {"ドゥ", "du"},
        {"シェ", "she"}, {"ジェ", "je"},  {"チェ", "che"},

        // Basic katakana
        {"ア", "a"},   {"イ", "i"},   {"ウ", "u"},   {"エ", "e"},   {"オ", "o"},
        {"カ", "ka"},  {"キ", "ki"},  {"ク", "ku"},  {"ケ", "ke"},  {"コ", "ko"},
        {"サ", "sa"},  {"シ", "shi"}, {"ス", "su"},  {"セ", "se"},  {"ソ", "so"},
        {"タ", "ta"},  {"チ", "chi"}, {"ツ", "tsu"}, {"テ", "te"},  {"ト", "to"},
        {"ナ", "na"},  {"ニ", "ni"},  {"ヌ", "nu"},  {"ネ", "ne"},  {"ノ", "no"},
        {"ハ", "ha"},  {"ヒ", "hi"},  {"フ", "fu"},  {"ヘ", "he"},  {"ホ", "ho"},
        {"マ", "ma"},  {"ミ", "mi"},  {"ム", "mu"},  {"メ", "me"},  {"モ", "mo"},
        {"ヤ", "ya"},  {"ユ", "yu"},  {"ヨ", "yo"},
        {"ラ", "ra"},  {"リ", "ri"},  {"ル", "ru"},  {"レ", "re"},  {"ロ", "ro"},
        {"ワ", "wa"},  {"ヲ", "wo"},  {"ン", "n"},

        // Dakuten / Handakuten
        {"ガ", "ga"},  {"ギ", "gi"},  {"グ", "gu"},  {"ゲ", "ge"},  {"ゴ", "go"},
        {"ザ", "za"},  {"ジ", "ji"},  {"ズ", "zu"},  {"ゼ", "ze"},  {"ゾ", "zo"},
        {"ダ", "da"},  {"ヂ", "ji"},  {"ヅ", "zu"},  {"デ", "de"},  {"ド", "do"},
        {"バ", "ba"},  {"ビ", "bi"},  {"ブ", "bu"},  {"ベ", "be"},  {"ボ", "bo"},
        {"パ", "pa"},  {"ピ", "pi"},  {"プ", "pu"},  {"ペ", "pe"},  {"ポ", "po"},

        // Small kana fallback
        {"ァ", "a"}, {"ィ", "i"}, {"ゥ", "u"}, {"ェ", "e"}, {"ォ", "o"},
        {"ャ", "ya"}, {"ュ", "yu"}, {"ョ", "yo"},
    };
    return table;
}

QString katakanaToRomaji(const QString &kata) {
    const auto &table = kanaTable();
    QString out;
    out.reserve(kata.size() * 2);

    bool geminate = false;
    for (int i = 0; i < kata.size(); ++i) {
        const QChar ch = kata.at(i);

        if (ch == QChar(0x30C3)) { // ッ (sokuon)
            geminate = true;
            continue;
        }

        if (ch == QChar(0x30FC)) { // ー (chouonpu)
            if (!out.isEmpty()) {
                const QChar last = out.at(out.size() - 1);
                if (last == 'a' || last == 'i' || last == 'u' || last == 'e' || last == 'o') {
                    out.append(last);
                }
            }
            geminate = false;
            continue;
        }

        QString roma;
        int step = 1;
        if (i + 1 < kata.size()) {
            const QString pair = kata.mid(i, 2);
            auto it = table.constFind(pair);
            if (it != table.constEnd()) {
                roma = it.value();
                step = 2;
            }
        }
        if (roma.isEmpty()) {
            auto it = table.constFind(QString(ch));
            if (it != table.constEnd()) {
                roma = it.value();
            }
        }

        if (!roma.isEmpty()) {
            if (geminate && !roma.isEmpty()) {
                const QChar c = roma.at(0);
                if (c != 'a' && c != 'i' && c != 'u' && c != 'e' && c != 'o' && c != 'n') {
                    out.append(c == 'c' ? QChar('t') : c);
                }
                geminate = false;
            }
            out.append(roma);
            i += (step - 1);
        } else {
            geminate = false;
            out.append(ch);
        }
    }
    return out;
}

#ifdef SWIFTIFY_HAS_MECAB
QString mecabToRomaji(const QString &text) {
    static std::mutex mutex;
    static std::unique_ptr<MeCab::Tagger> tagger;

    std::lock_guard<std::mutex> lock(mutex);
    if (!tagger) {
        tagger.reset(MeCab::createTagger(""));
    }
    if (!tagger) {
        return katakanaToRomaji(normalizeToKatakana(text));
    }

    const QByteArray utf8 = text.toUtf8();
    const MeCab::Node *node = tagger->parseToNode(utf8.constData());
    if (!node) {
        return katakanaToRomaji(normalizeToKatakana(text));
    }

    QStringList tokens;
    for (; node; node = node->next) {
        if (node->stat == MECAB_BOS_NODE || node->stat == MECAB_EOS_NODE) {
            continue;
        }
        const QString surface = QString::fromUtf8(node->surface, int(node->length));
        if (surface.trimmed().isEmpty()) {
            continue;
        }

        QString reading;
        if (node->feature) {
            const QStringList fields = QString::fromUtf8(node->feature).split(',');
            if (fields.size() > 7 && fields.at(7) != QStringLiteral("*")) {
                reading = fields.at(7);
            }
        }

        const QString source = reading.isEmpty() ? normalizeToKatakana(surface) : reading;
        const QString roma = katakanaToRomaji(source);
        if (!roma.isEmpty()) {
            tokens.append(roma);
        }
    }
    return tokens.join(' ');
}
#endif

} // namespace

bool containsJapanese(const QString &text) {
    for (QChar ch : text) {
        if (isKanaOrKanji(ch)) {
            return true;
        }
    }
    return false;
}

QString toRomaji(const QString &text) {
    if (!containsJapanese(text)) {
        return {};
    }
#ifdef SWIFTIFY_HAS_MECAB
    return mecabToRomaji(text);
#else
    return katakanaToRomaji(normalizeToKatakana(text));
#endif
}

} // namespace swiftify
