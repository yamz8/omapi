#include "environments.h"

#include <algorithm>

namespace {

// The first included pair with this key, or nullptr. A disabled pair is not a
// value: it must not shadow a later pair or a global of the same name.
const Pair *included(const QVector<Pair> &pairs, const QString &name) {
    const auto found = std::find_if(pairs.cbegin(), pairs.cend(), [&](const Pair &pair) {
        return pair.included && pair.key == name;
    });
    return found == pairs.cend() ? nullptr : &(*found);
}

} // namespace

QString substituteScoped(const QString &input, const QVector<Environment> &environments, const QString &activeId,
                         const QVector<Pair> &globals, QStringList *missing) {
    const QVector<Pair> *active = nullptr;
    for (int i = 0; i < environments.size(); ++i) {
        if (environments.at(i).id == activeId) {
            active = &environments.at(i).variables;
            break;
        }
    }

    QString out;
    for (int i = 0; i < input.size();) {
        if (input.at(i) == QLatin1Char('{') && i + 1 < input.size() && input.at(i + 1) == QLatin1Char('{')) {
            const int end = input.indexOf(QStringLiteral("}}"), i + 2);
            if (end < 0) {
                // An unclosed brace is text the user typed, not a name we failed to find.
                out += input.at(i);
                ++i;
                continue;
            }
            const QString name = input.mid(i + 2, end - (i + 2)).trimmed();
            const Pair *found = active ? included(*active, name) : nullptr;
            if (!found)
                found = included(globals, name);
            if (!found) {
                if (missing && !name.isEmpty())
                    missing->append(name);
                // Leave the original placeholder, spaces and all, so the caller
                // can show the text that was typed.
                out += input.mid(i, end + 2 - i);
            } else {
                // Insert the value without scanning it. A value of {{other}} is
                // data, and scanning it could loop.
                out += found->value;
            }
            i = end + 2;
        } else {
            out += input.at(i);
            ++i;
        }
    }
    return out;
}
