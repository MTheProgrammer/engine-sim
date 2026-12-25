#ifndef PIRANHA_PKEY_VALUE_LOOKUP_H
#define PIRANHA_PKEY_VALUE_LOOKUP_H

#include "memory_tracker.h"

#include <cstddef>
#include <unordered_map>
#include <vector>

namespace piranha {

    template <typename KeyType, typename ValueType>
    class PKeyValueLookup {
    private:
        struct KeyValuePair {
            const KeyType *key;
            ValueType *value;
        };

    public:
        PKeyValueLookup() {
            /* void */
        }

        ~PKeyValueLookup() {
            /* void */
        }

        int getEntryCount() const {
            return (int)m_lookupTable.size();
        }

        ValueType *lookup(const KeyType *key) const {
            const auto range = m_index.equal_range(hash(key));
            for (auto i = range.first; i != range.second; ++i) {
                const KeyValuePair &entry = m_lookupTable[i->second];
                if (key == nullptr || entry.key == nullptr) {
                    if (key == entry.key) return entry.value;
                }
                else if (*entry.key == *key) {
                    return entry.value;
                }
            }

            return nullptr;
        }

        ValueType *get(int index) const {
            return m_lookupTable[index].value;
        }

        template <typename T>
        ValueType *newValue(const KeyType *key) {
            ValueType *current = lookup(key);
            if (current != nullptr) return current;

            KeyValuePair kvp;
            kvp.key = key;
            kvp.value = TRACK(new T());

            m_index.emplace(hash(key), m_lookupTable.size());
            m_lookupTable.push_back(kvp);

            return kvp.value;
        }

        ValueType *newValue(const KeyType *key) {
            return newValue<ValueType>(key);
        }

        void destroy() {
            for (KeyValuePair &kvp : m_lookupTable) {
                delete FTRACK(kvp.value);
            }
        }

    protected:
        // No two entries have equal keys (newValue), so the order in which equal hashes are tried does not matter.
        static std::size_t hash(const KeyType *key) { return (key != nullptr) ? key->getHash() : 0; }

        std::unordered_multimap<std::size_t, std::size_t> m_index;
        std::vector<KeyValuePair> m_lookupTable;
    };

} /* namespace piranha */

#endif /* PIRANHA_PKEY_VALUE_LOOKUP_H */
