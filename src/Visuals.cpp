#include "Visuals.hpp"
#include "Echo.hpp"
#include "Pathfinder.hpp"
#include "Sim.hpp"

#include <algorithm>
#include <deque>

using namespace geode::prelude;

namespace echo::visuals {

    namespace {
        struct Box {
            CCRect r1;
            bool has2 = false;
            CCRect r2;
        };

        std::deque<Box> g_trail;
        Ref<CCDrawNode> g_trailNode;
        Ref<CCDrawNode> g_trajNode;
        PlayLayer* g_owner = nullptr;
        unsigned g_frame = 0;

        CCNode* spaceOf(PlayLayer* pl) {
            if (pl->m_player1 && pl->m_player1->getParent()) {
                return pl->m_player1->getParent();
            }
            return pl->m_objectLayer;
        }

        void attach(PlayLayer* pl, Ref<CCDrawNode>& node, int z) {
            if (g_owner != pl) {
                g_trailNode = nullptr;
                g_trajNode = nullptr;
                g_trail.clear();
                g_owner = pl;
            }
            auto parent = spaceOf(pl);
            if (!parent) {
                return;
            }
            if (!node || node->getParent() != parent) {
                if (node) {
                    node->removeFromParent();
                }
                node = Ref<CCDrawNode>(CCDrawNode::create());
                parent->addChild(node, z);
            }
        }

        void drawRect(CCDrawNode* n, CCRect const& r, ccColor4F border) {
            CCPoint v[4] = {
                {r.getMinX(), r.getMinY()}, {r.getMaxX(), r.getMinY()},
                {r.getMaxX(), r.getMaxY()}, {r.getMinX(), r.getMaxY()},
            };
            n->drawPolygon(v, 4, {0.f, 0.f, 0.f, 0.f}, 0.6f, border);
        }
    }

    void clearAll() {
        if (g_trailNode) {
            g_trailNode->clear();
        }
        if (g_trajNode) {
            g_trajNode->clear();
        }
        g_trail.clear();
    }

    void updateTrail(PlayLayer* pl) {
        if (!pl || !pl->m_player1) {
            return;
        }
        if (!cfg::flag("hitbox-trail")) {
            if (g_trailNode) {
                g_trailNode->clear();
                g_trail.clear();
            }
            return;
        }
        attach(pl, g_trailNode, 90);
        if (!g_trailNode) {
            return;
        }

        Box b;
        b.r1 = pl->m_player1->getObjectRect();
        if (pl->m_gameState.m_isDualMode && pl->m_player2) {
            b.has2 = true;
            b.r2 = pl->m_player2->getObjectRect();
        }
        g_trail.push_back(b);
        size_t const len = static_cast<size_t>(std::clamp(cfg::number("trail-len", 40.0), 2.0, 400.0));
        while (g_trail.size() > len) {
            g_trail.pop_front();
        }

        g_trailNode->clear();
        float const n = static_cast<float>(g_trail.size());
        float i = 0.f;
        for (auto const& box : g_trail) {
            i += 1.f;
            float a = 0.15f + 0.75f * (i / n);
            drawRect(g_trailNode, box.r1, {0.2f, 0.85f, 1.f, a});
            if (box.has2) {
                drawRect(g_trailNode, box.r2, {1.f, 0.6f, 0.2f, a});
            }
        }
    }

    void updateTrajectory(PlayLayer* pl) {
        if (!cfg::flag("traj")) {
            if (g_trajNode) {
                g_trajNode->clear();
            }
            return;
        }
        auto& s = State::get();
        if (!pl || !pl->m_player1 || sim::running() || Pathfinder::get().active() || s.mode != Mode::Idle || s.stepper
            || pl->m_isPaused || pl->m_levelEndAnimationStarted || pl->m_player1->m_isDead) {
            if (g_trajNode) {
                g_trajNode->clear();
            }
            return;
        }
        // the prediction is a heavy operation: refresh a few times per second only
        if (++g_frame % 4 != 0) {
            return;
        }
        attach(pl, g_trajNode, 95);
        if (!g_trajNode) {
            return;
        }

        uint32_t const len = static_cast<uint32_t>(std::clamp(cfg::number("traj-len", 60.0), 10.0, 240.0));
        double const savedExtra = pl->m_extraDelta;
        bool const holding = pl->m_player1->m_holdingButtons[1];

        sim::setHeld(holding);
        auto snap = sim::capture(pl, 0);
        if (!snap) {
            return;
        }

        auto run = [&](bool hold, ccColor4F color, bool markDeath) {
            sim::restore(pl, snap);
            CCPoint prev = pl->m_player1->getPosition();
            for (uint32_t i = 0; i < len; ++i) {
                sim::tick(pl, hold);
                CCPoint cur = pl->m_player1->getPosition();
                if (sim::died()) {
                    if (markDeath) {
                        g_trajNode->drawDot(cur, 3.f, {1.f, 0.2f, 0.2f, 1.f});
                    }
                    break;
                }
                if (i % 2 == 0) {
                    g_trajNode->drawSegment(prev, cur, 0.7f, color);
                    prev = cur;
                }
                if (sim::completed()) {
                    break;
                }
            }
        };

        g_trajNode->clear();
        run(false, {1.f, 0.35f, 0.35f, 0.9f}, true);   // button released: red
        run(true, {0.35f, 1.f, 0.45f, 0.9f}, true);    // button held: green

        // put everything back exactly like it was
        sim::restore(pl, snap);
        pl->m_extraDelta = savedExtra;
        pl->m_player1->m_holdingButtons[1] = holding;
    }

}
