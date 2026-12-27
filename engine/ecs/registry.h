#pragma once
// Entity/component storage: one sparse set per component type.
//
//   Entity e = registry.create();
//   registry.add<Transform>(e, {...});
//   registry.each<Transform, Velocity>([&](Entity e, Transform& t, Velocity& v) { ... });
//
// Meant for thousands to about a hundred thousand gameplay objects. Vegetation, terrain chunks and particles
// are not entities; they live in their own GPU-friendly arrays.
//
// Inside each(): changing component values is fine; destroying or adding/removing components is not. Collect the
// entities and change them afterwards. Pointers and references are invalidated by adding the same component type.
#include "core/assert.h"
#include "core/handle.h"

#include <algorithm>
#include <memory>
#include <tuple>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace exo {

struct EntityTag;
using Entity = Handle<EntityTag>;

class Registry : NonCopyable {
public:
    Entity create() {
        EXO_ASSERT(m_iterating == 0, "entity created during each()");
        return m_entities.insert({});
    }

    void destroy(Entity e) {
        EXO_ASSERT(m_iterating == 0, "entity destroyed during each()");
        if (!alive(e)) return;
        for (auto& [type, pool] : m_pools) pool->remove(e.index);
        m_entities.remove(e);
    }

    [[nodiscard]] bool alive(Entity e) const { return m_entities.get(e) != nullptr; }
    [[nodiscard]] size_t entityCount() const { return m_entities.size(); }

    template <typename T> T& add(Entity e, T value = {}) {
        EXO_ASSERT(alive(e), "add on a dead entity");
        EXO_ASSERT(m_iterating == 0, "component added during each()");
        return pool<T>().insert(e, std::move(value));
    }

    template <typename T> void remove(Entity e) {
        EXO_ASSERT(m_iterating == 0, "component removed during each()");
        if (alive(e)) pool<T>().remove(e.index);
    }

    template <typename T> [[nodiscard]] T* tryGet(Entity e) { return alive(e) ? pool<T>().find(e.index) : nullptr; }

    template <typename T> [[nodiscard]] T& get(Entity e) {
        T* p = tryGet<T>(e);
        EXO_ASSERT(p, "entity {} has no such component", e.index);
        return *p;
    }

    template <typename T> [[nodiscard]] bool has(Entity e) { return tryGet<T>(e) != nullptr; }

    // Visits every entity with all the listed components, in the storage order of the rarest one.
    template <typename... Ts, typename F> void each(F&& f) {
        static_assert(sizeof...(Ts) > 0);
        auto pools = std::tie(pool<Ts>()...);
        const PoolBase* smallest = nullptr;
        ((smallest = !smallest || pool<Ts>().owners.size() < smallest->owners.size() ? &pool<Ts>() : smallest), ...);
        const IterationGuard guard(m_iterating);
        for (const Entity e : smallest->owners) {
            const std::tuple<Ts*...> found{std::get<Pool<Ts>&>(pools).find(e.index)...};
            if ((std::get<Ts*>(found) && ...)) f(e, *std::get<Ts*>(found)...);
        }
    }

    // Contiguous storage for one component, for jobs and bulk uploads.
    template <typename T> [[nodiscard]] std::vector<T>& data() { return pool<T>().values; }
    template <typename T> [[nodiscard]] const std::vector<Entity>& owners() { return pool<T>().owners; }

private:
    static constexpr u32 kNone = ~0u;

    struct PoolBase {
        virtual ~PoolBase() = default;
        virtual void remove(u32 entityIndex) = 0;
        std::vector<u32> sparse;    // entity index -> dense index
        std::vector<Entity> owners; // dense index -> entity
        [[nodiscard]] u32 dense(u32 entityIndex) const {
            return entityIndex < sparse.size() ? sparse[entityIndex] : kNone;
        }
    };

    template <typename T> struct Pool final : PoolBase {
        std::vector<T> values;

        T* find(u32 entityIndex) {
            const u32 d = dense(entityIndex);
            return d == kNone ? nullptr : &values[d];
        }
        T& insert(Entity e, T value) {
            if (T* existing = find(e.index)) return *existing = std::move(value);
            if (e.index >= sparse.size()) sparse.resize(std::max<size_t>(e.index + 1, sparse.size() * 2), kNone);
            sparse[e.index] = static_cast<u32>(values.size());
            owners.push_back(e);
            return values.emplace_back(std::move(value));
        }
        void remove(u32 entityIndex) override {
            const u32 d = dense(entityIndex);
            if (d == kNone) return;
            const u32 last = static_cast<u32>(values.size()) - 1;
            if (d != last) {
                values[d] = std::move(values[last]);
                owners[d] = owners[last];
                sparse[owners[d].index] = d;
            }
            values.pop_back();
            owners.pop_back();
            sparse[entityIndex] = kNone;
        }
    };

    struct IterationGuard {
        explicit IterationGuard(int& c) : count(c) { ++count; }
        ~IterationGuard() { --count; }
        int& count;
    };

    template <typename T> Pool<T>& pool() {
        auto& p = m_pools[std::type_index(typeid(T))];
        if (!p) p = std::make_unique<Pool<T>>();
        return static_cast<Pool<T>&>(*p);
    }

    struct Empty {};
    HandlePool<Empty, EntityTag> m_entities;
    std::unordered_map<std::type_index, std::unique_ptr<PoolBase>> m_pools;
    int m_iterating = 0;
};

} // namespace exo
