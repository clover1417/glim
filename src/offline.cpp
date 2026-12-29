#include "offline.h"
#include "acronyms.h"
#include <QCoreApplication>
#include <QFile>
#include <QtConcurrentMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace glim {
namespace {
// Longer runs of words are menus, tables or code, which gain nothing from more context.
constexpr int longest = 90;
constexpr int finish = 0;

std::string_view mapped(QFile& file, const QString& name) {
    auto path = QCoreApplication::applicationDirPath() + "/en-vi/" + name;
    if (!QFile::exists(path))
        path = QCoreApplication::applicationDirPath() + "/../share/glim/en-vi/" + name;
    file.setFileName(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const auto size = file.size();
    const auto* data = file.map(0, size);
    // Closing releases the descriptor. The mapping lasts until Offline destroys the file.
    file.close();
    file.moveToThread(nullptr);
    return data ? std::string_view(reinterpret_cast<const char*>(data), size) : std::string_view{};
}
// The source most pieces of a word came from. The first piece decides a draw.
int elected(const QVector<int>& votes) {
    return *std::ranges::max_element(votes, {},
                                     [&](int source) { return std::ranges::count(votes, source); });
}
QVector<QStringList> sentences(const QStringList& words) {
    QVector<QStringList> result;
    for (int i = 0; i < words.size(); ++i) {
        if (!i || endsSentence(words[i - 1]) || result.last().size() == longest)
            result.append(QStringList{});
        result.last() << words[i];
    }
    return result;
}
int place(const Block& block, int begin, int source) {
    return source < 0 || isParticle(block.words[begin + source].key()) ? -1 : begin + source;
}
QStringList texts(const Block& block) {
    QStringList words;
    for (const auto& word : block.words)
        words << word.text;
    return words;
}
} // namespace

double likeness(const Direction& a, const Direction& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}

Offline::Offline() {
    const auto vocabulary = mapped(vocabularyFile, "vocab.spm");
    const auto model = mapped(modelFile, "model.bin");
    const auto shortlist = mapped(shortlistFile, "shortlist.bin");
    if (vocabulary.empty() || model.empty() || shortlist.empty())
        return;
    pieces.emplace(vocabulary);
    if (pieces->available() && pieces->size() == Network::vocabulary)
        network.emplace(model, shortlist);
    if (!available())
        return;
    std::array<int, Network::width> sums{};
    for (int id = 0; id < Network::vocabulary; ++id) {
        const auto row = network->vectorOf(id);
        for (int i = 0; i < Network::width; ++i)
            sums[i] += row[i];
    }
    for (const int sum : sums)
        middle.push_back(float(sum) / Network::vocabulary);
}
const Offline& Offline::shared() {
    static const Offline offline;
    return offline;
}
Offline::Sentence Offline::translate(const QStringList& words) const {
    const auto key = words.join(' ');
    {
        const QMutexLocker guard(&lock);
        if (const auto* found = known.object(key))
            return *found;
    }
    auto input = pieces->encode(words);
    input.ids.push_back(finish);
    const auto output = network->translate(input.ids);
    Sentence result;
    QByteArray text;
    QVector<int> votes;
    auto close = [&] {
        if (text.isEmpty())
            return;
        result.words << QString::fromUtf8(text).normalized(QString::NormalizationForm_C);
        result.source << elected(votes);
        text.clear();
        votes.clear();
    };
    for (size_t i = 0; i < output.ids.size(); ++i) {
        auto piece = pieces->text(output.ids[i]);
        if (Pieces::startsWord(piece)) {
            close();
            piece.remove(0, 3);
        }
        if (piece.isEmpty())
            continue;
        text += piece;
        const size_t at = output.source[i];
        votes << (at < input.word.size() ? input.word[at] : -1);
    }
    close();
    const QMutexLocker guard(&lock);
    known.insert(key, new Sentence(result));
    return result;
}
Rendering Offline::translate(const Block& block) const {
    Rendering result;
    if (!available())
        return result;
    int begin = 0;
    for (const auto& sentence : sentences(texts(block))) {
        const auto part = translate(sentence);
        result.words += part.words;
        for (const int source : part.source)
            result.source << place(block, begin, source);
        begin += sentence.size();
    }
    result.text = result.words.join(' ');
    return result;
}
QVector<int> Offline::align(const QStringList& words, const QStringList& translated) const {
    auto input = pieces->encode(words);
    const auto output = pieces->encode(translated);
    input.ids.push_back(finish);
    const auto sources = network->align(input.ids, output.ids);
    QVector<QVector<int>> votes(translated.size());
    for (size_t i = 0; i < sources.size(); ++i) {
        const size_t at = sources[i];
        votes[output.word[i]] << (at < input.word.size() ? input.word[at] : -1);
    }
    QVector<int> result;
    for (const auto& word : votes)
        result << (word.isEmpty() ? -1 : elected(word));
    return result;
}
QVector<int> Offline::align(const Block& block, const Rendering& translated) const {
    const auto english = sentences(texts(block)), vietnamese = sentences(translated.words);
    // Sentences that were joined or split leave nothing to compare.
    if (!available() || english.size() != vietnamese.size())
        return {};
    QVector<int> result;
    int begin = 0;
    for (int i = 0; i < english.size(); ++i) {
        for (const int source : align(english[i], vietnamese[i]))
            result << place(block, begin, source);
        begin += english[i].size();
    }
    return result;
}
QString Offline::translate(const QString& phrase) const {
    return available() ? translate(phrase.split(' ', Qt::SkipEmptyParts)).words.join(' ') : QString{};
}
void Offline::prepare(const Block& block) const {
    // A game keeps the other processor cores for itself.
    if (block.game)
        translate(block);
    else {
        QStringList parts;
        for (const auto& sentence : sentences(texts(block)))
            parts << sentence.join(' ');
        prepare(parts);
    }
    // These look at the translation of the text.
    QStringList explanations;
    for (const auto& acronym : acronyms(block))
        explanations += acronym.untranslated();
    prepare(explanations);
}
void Offline::prepare(QStringList phrases) const {
    phrases.removeDuplicates();
    {
        const QMutexLocker guard(&lock);
        phrases.removeIf([&](const QString& phrase) {
            return known.contains(phrase.split(' ', Qt::SkipEmptyParts).join(' '));
        });
    }
    QtConcurrent::blockingMap(phrases, [&](const QString& phrase) { translate(phrase); });
}
Direction Offline::topic(const QStringList& words) const {
    std::vector<float> sum(Network::width);
    if (!available())
        return sum;
    const auto parts = pieces->encode(words);
    for (const int id : parts.ids) {
        const auto row = network->vectorOf(id);
        std::array<float, Network::width> vector;
        float length = 0;
        for (int i = 0; i < Network::width; ++i) {
            vector[i] = row[i] - middle[i];
            length += vector[i] * vector[i];
        }
        constexpr float usual = 1e-4f;
        const float weight =
            usual / (usual + std::exp(pieces->score(id))) / std::sqrt(std::max(length, 1e-6f));
        for (int i = 0; i < Network::width; ++i)
            sum[i] += vector[i] * weight;
    }
    const float length = std::sqrt(std::inner_product(sum.begin(), sum.end(), sum.begin(), 0.f));
    for (auto& value : sum)
        value /= std::max(length, 1e-6f);
    return sum;
}
} // namespace glim
