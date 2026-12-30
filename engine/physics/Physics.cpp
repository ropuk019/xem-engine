#include "physics/Physics.h"

namespace xem {

PhysicsWorld::Shape PhysicsWorld::makeShape(Scene& scene, Entity e) const {
    Shape s;
    s.entity = e;
    auto* col = scene.registry.get<Collider>(e);
    Vec3 pos = scene.worldPosition(e);
    Vec3 scale{1, 1, 1};
    if (auto* t = scene.registry.get<Transform>(e)) scale = t->scale;
    if (col) {
        s.kind = col->shape;
        s.trigger = col->trigger;
        s.center = pos + col->center;
        s.half = col->halfExtents * scale;
        s.radius = col->radius * std::max({scale.x, scale.y, scale.z});
        s.height = col->height * std::max(scale.y, 0.01f);
    } else {
        s.center = pos;
        s.half = {.5f, .5f, .5f};
    }
    return s;
}

std::vector<PhysicsWorld::Shape> PhysicsWorld::collectShapes(Scene& scene) const {
    std::vector<Shape> out;
    for (Entity e : scene.registry.allEntities())
        if (scene.registry.has<Collider>(e)) out.push_back(makeShape(scene, e));
    return out;
}

float PhysicsWorld::terrainHeight(Scene& scene, float x, float z) const {
    for (Entity e : scene.registry.allEntities()) {
        if (auto* t = scene.registry.get<TerrainComp>(e)) return t->heightAt(x, z);
    }
    return 0.0f;
}

bool PhysicsWorld::capsuleHitsShape(const Vec3& feet, float radius, float height,
                                    const Shape& s, Vec3* pushOut) const {
    float r = radius;
    float y0 = feet.y + r;
    float y1 = feet.y + std::max(r * 2, height - r);
    Vec3 segA{feet.x, y0, feet.z}, segB{feet.x, y1, feet.z};

    if (s.kind == 1) { // sphere
        Vec3 q = closestPointOnSegment(s.center, segA, segB);
        float d = Vec3::distance(q, s.center);
        float rr = r + s.radius;
        if (d < rr) {
            if (pushOut) {
                Vec3 n = (q - s.center);
                if (n.lengthSq() < 1e-8f) n = {0, 1, 0};
                *pushOut = n.normalized() * (rr - d);
            }
            return true;
        }
        return false;
    }

    if (s.kind == 2) { // capsule: approximate with its vertical segment + radii
        Vec3 ca{s.center.x, s.center.y - s.height * .5f + s.radius, s.center.z};
        Vec3 cb{s.center.x, s.center.y + s.height * .5f - s.radius, s.center.z};
        Vec3 q1 = closestPointOnSegment(ca, segA, segB);
        Vec3 q2 = closestPointOnSegment(q1, ca, cb);
        float d = Vec3::distance(q1, q2);
        float rr = r + s.radius;
        if (d < rr) {
            if (pushOut) *pushOut = {0, 0, 0};
            return true;
        }
        return false;
    }

    // Box (AABB). A small epsilon keeps an exactly-tangent capsule (feet
    // resting on a floor) from blocking horizontal movement.
    Vec3 bmin = s.center - s.half, bmax = s.center + s.half;
    float segMinY = segA.y, segMaxY = segB.y;
    float yOnSeg;
    if (bmax.y < segMinY) yOnSeg = segMinY;
    else if (bmin.y > segMaxY) yOnSeg = segMaxY;
    else yOnSeg = clampv((bmin.y + bmax.y) * .5f, segMinY, segMaxY);

    Vec3 probe{feet.x, yOnSeg, feet.z};
    Vec3 q{clampv(probe.x, bmin.x, bmax.x), clampv(probe.y, bmin.y, bmax.y),
           clampv(probe.z, bmin.z, bmax.z)};
    Vec3 segPoint{feet.x, clampv(q.y, segMinY, segMaxY), feet.z};
    float dist = Vec3::distance(q, segPoint);
    if (dist < r - 0.002f) {
        if (pushOut) {
            Vec3 n = segPoint - q;
            if (n.lengthSq() < 1e-8f) {
                // Segment inside box: push up.
                n = {0, 1, 0};
                *pushOut = n * (r + 0.05f);
            } else {
                *pushOut = n.normalized() * (r - dist + 0.001f);
            }
        }
        return true;
    }
    return false;
}

void PhysicsWorld::moveCharacter(Scene& scene, Entity e, const Vec3& wish,
                                 bool jump, float dt) {
    scene.updateTransforms();
    auto* cc = scene.registry.get<CharacterControllerComp>(e);
    auto* tr = scene.registry.get<Transform>(e);
    if (!cc || !tr) return;

    gravity = scene.gravity();
    float r = cc->radius, h = cc->height;

    cc->velocity.y += gravity.y * dt;
    if (cc->grounded && jump) {
        cc->velocity.y = cc->jumpSpeed;
        cc->grounded = false;
    }
    Vec3 w = wish;
    if (w.lengthSq() > 1) w = w.normalized();
    cc->velocity.x = w.x * cc->moveSpeed;
    cc->velocity.z = w.z * cc->moveSpeed;

    std::vector<Shape> shapes = collectShapes(scene);
    auto blocked = [&](const Vec3& p) -> bool {
        if (p.y < terrainHeight(scene, p.x, p.z) - 0.08f) return true;
        for (const Shape& s : shapes) {
            if (s.entity == e || s.trigger) continue;
            if (scene.registry.has<CharacterControllerComp>(s.entity)) continue;
            if (capsuleHitsShape(p, r, h, s)) return true;
        }
        return false;
    };

    Vec3 p = tr->position;
    cc->grounded = false;

    float dx = cc->velocity.x * dt;
    if (std::abs(dx) > 1e-7f) {
        Vec3 np = p; np.x += dx;
        if (!blocked(np)) p.x = np.x;
        else cc->velocity.x = 0;
    }
    float dz = cc->velocity.z * dt;
    if (std::abs(dz) > 1e-7f) {
        Vec3 np = p; np.z += dz;
        if (!blocked(np)) p.z = np.z;
        else cc->velocity.z = 0;
    }
    float dy = cc->velocity.y * dt;
    Vec3 np = p; np.y += dy;
    float th = terrainHeight(scene, np.x, np.z);
    if (np.y <= th) {
        p.y = th;
        cc->velocity.y = 0;
        cc->grounded = true;
    } else if (blocked(np)) {
        if (dy < 0) cc->grounded = true;
        cc->velocity.y = 0;
    } else {
        p.y = np.y;
    }

    // Ground probe for stable grounding flags.
    if (!cc->grounded) {
        Vec3 probe = p; probe.y -= 0.10f;
        bool ground = p.y <= terrainHeight(scene, p.x, p.z) + 0.03f;
        if (!ground) {
            for (const Shape& s : shapes) {
                if (s.entity == e || s.trigger) continue;
                if (scene.registry.has<CharacterControllerComp>(s.entity)) continue;
                if (capsuleHitsShape(probe, r, h, s)) { ground = true; break; }
            }
        }
        if (ground && cc->velocity.y <= 0.01f) cc->grounded = true;
    }

    tr->position = p;
    cc->velocity.x = 0; // horizontal is wish-driven each frame; keep y for gravity
    cc->velocity.z = 0;
}

void PhysicsWorld::separateCharacters(Scene& scene) {
    struct C { Entity e; Vec3 pos; float r; };
    std::vector<C> chars;
    for (Entity e : scene.registry.allEntities()) {
        auto* cc = scene.registry.get<CharacterControllerComp>(e);
        auto* tr = scene.registry.get<Transform>(e);
        if (cc && tr) chars.push_back({e, tr->position, cc->radius});
    }
    for (size_t i = 0; i < chars.size(); ++i)
        for (size_t j = i + 1; j < chars.size(); ++j) {
            Vec3 d = chars[j].pos - chars[i].pos;
            d.y = 0;
            float dist = d.length();
            float minD = chars[i].r + chars[j].r;
            if (dist < minD && std::abs(chars[i].pos.y - chars[j].pos.y) < 1.6f) {
                Vec3 n = dist > 1e-5f ? d / dist : Vec3{1, 0, 0};
                float push = (minD - dist) * 0.5f;
                if (auto* ta = scene.registry.get<Transform>(chars[i].e)) ta->position = ta->position - n * push;
                if (auto* tb = scene.registry.get<Transform>(chars[j].e)) tb->position = tb->position + n * push;
            }
        }
}

RayHit PhysicsWorld::raycast(Scene& scene, const Vec3& origin, const Vec3& dirIn,
                             float maxDistance, Entity ignore) {
    scene.updateTransforms();
    Vec3 dir = dirIn.normalized();
    RayHit best;
    best.distance = maxDistance;
    for (const Shape& s : collectShapes(scene)) {
        if (s.entity == ignore) continue;
        float t = 1e30f;
        bool hit = false;
        Vec3 normal{0, 1, 0};
        if (s.kind == 1) {
            hit = raySphere(origin, dir, s.center, s.radius, t);
            if (hit) normal = (origin + dir * t - s.center).normalized();
        } else if (s.kind == 2) {
            Capsule cap;
            cap.radius = s.radius;
            cap.a = {s.center.x, s.center.y - s.height * .5f + s.radius, s.center.z};
            cap.b = {s.center.x, s.center.y + s.height * .5f - s.radius, s.center.z};
            hit = rayCapsule(origin, dir, cap, t);
        } else {
            AABB box{s.center - s.half, s.center + s.half};
            float tmin, tmax;
            if (box.rayHit(origin, dir, tmin, tmax) && tmin >= 0) {
                t = tmin;
                hit = true;
                Vec3 p = origin + dir * t;
                Vec3 c = box.center();
                Vec3 d = p - c;
                Vec3 h = box.half();
                float ax = std::abs(d.x / h.x), ay = std::abs(d.y / h.y), az = std::abs(d.z / h.z);
                if (ax >= ay && ax >= az) normal = {d.x >= 0 ? 1.f : -1.f, 0, 0};
                else if (ay >= az) normal = {0, d.y >= 0 ? 1.f : -1.f, 0};
                else normal = {0, 0, d.z >= 0 ? 1.f : -1.f};
            }
        }
        if (hit && t < best.distance) {
            best.hit = true;
            best.distance = t;
            best.entity = s.entity.id;
            best.point = origin + dir * t;
            best.normal = normal;
        }
    }
    // Terrain ray (heightfield march) so shots/ground probes hit terrain.
    for (Entity e : scene.registry.allEntities()) {
        auto* ter = scene.registry.get<TerrainComp>(e);
        if (!ter) continue;
        // Step along the ray and compare against terrain height.
        float step = 0.5f;
        for (float t = 0; t < maxDistance; t += step) {
            Vec3 p = origin + dir * t;
            float h = ter->heightAt(p.x, p.z);
            if (p.y <= h) {
                if (t < best.distance) {
                    best.hit = true;
                    best.distance = t;
                    best.entity = e.id;
                    best.point = p;
                    best.normal = {0, 1, 0};
                }
                break;
            }
        }
    }
    return best;
}

void PhysicsWorld::drawDebug(Scene& scene, DebugDraw& debug) {
    for (const Shape& s : collectShapes(scene)) {
        Vec3 h = s.kind == 1 ? Vec3{s.radius, s.radius, s.radius} : s.half;
        debug.box(AABB::fromCenterHalf(s.center, h), {0.3f, 1.0f, 0.5f, 1});
    }
}

// ---------------------------------------------------------------------------
// Rigid body simulation
// ---------------------------------------------------------------------------
namespace {
struct BodyRec {
    Entity e;
    RigidBody* rb = nullptr;
    Collider* col = nullptr;
    Transform* tr = nullptr;
    PhysicsWorld::Shape shape;
};

// Contact normal points from B toward A (A is first body).
struct Contact { Vec3 normal; float depth; Vec3 point; };

bool contactBetween(const PhysicsWorld::Shape& A, const PhysicsWorld::Shape& B, Contact& c) {
    if (A.kind == 0 && B.kind == 0) {
        Vec3 amin = A.center - A.half, amax = A.center + A.half;
        Vec3 bmin = B.center - B.half, bmax = B.center + B.half;
        if (amax.x < bmin.x || amin.x > bmax.x || amax.y < bmin.y || amin.y > bmax.y ||
            amax.z < bmin.z || amin.z > bmax.z)
            return false;
        float ox = std::min(amax.x - bmin.x, bmax.x - amin.x);
        float oy = std::min(amax.y - bmin.y, bmax.y - amin.y);
        float oz = std::min(amax.z - bmin.z, bmax.z - amin.z);
        c.depth = std::min({ox, oy, oz});
        Vec3 ca = A.center, cb = B.center;
        if (ox <= oy && ox <= oz) c.normal = {ca.x >= cb.x ? 1.f : -1.f, 0, 0};
        else if (oy <= oz) c.normal = {0, ca.y >= cb.y ? 1.f : -1.f, 0};
        else c.normal = {0, 0, ca.z >= cb.z ? 1.f : -1.f};
        c.point = (A.center + B.center) * .5f;
        return true;
    }
    // Sphere vs box / sphere.
    const PhysicsWorld::Shape* sph = nullptr;
    const PhysicsWorld::Shape* oth = nullptr;
    bool sphIsA = true;
    if (A.kind == 1) { sph = &A; oth = &B; sphIsA = true; }
    else if (B.kind == 1) { sph = &B; oth = &A; sphIsA = false; }
    if (sph) {
        Vec3 q;
        if (oth->kind == 1) {
            q = oth->center;
        } else {
            Vec3 mn = oth->center - oth->half, mx = oth->center + oth->half;
            q = {clampv(sph->center.x, mn.x, mx.x), clampv(sph->center.y, mn.y, mx.y),
                 clampv(sph->center.z, mn.z, mx.z)};
        }
        Vec3 d = sph->center - q;
        float dist = d.length();
        float rr = sph->radius + (oth->kind == 1 ? oth->radius : 0);
        if (dist >= rr) return false;
        Vec3 n = dist > 1e-6f ? d / dist : Vec3{0, 1, 0};
        // Normal must point from B toward A.
        c.normal = sphIsA ? n : -n;
        c.depth = rr - dist;
        c.point = q;
        return true;
    }
    return false;
}
} // namespace

void PhysicsWorld::step(Scene& scene, float dt) {
    scene.updateTransforms();
    events.clear();
    contactCount = 0;
    gravity = scene.gravity();

    std::vector<BodyRec> bodies;
    for (Entity e : scene.registry.allEntities()) {
        auto* col = scene.registry.get<Collider>(e);
        auto* tr = scene.registry.get<Transform>(e);
        if (!col || !tr) continue; // collider-only entities are static bodies
        BodyRec r;
        r.e = e;
        r.rb = scene.registry.get<RigidBody>(e);
        r.col = col;
        r.tr = tr;
        r.shape = makeShape(scene, e);
        bodies.push_back(r);
    }
    bodyCount = (int)bodies.size();

    auto isDynamic = [](const RigidBody* rb) { return rb && rb->bodyType == 1; };
    auto velOf = [](const RigidBody* rb) { return rb && rb->bodyType == 1 ? rb->velocity : Vec3{}; };

    // Integrate.
    for (BodyRec& b : bodies) {
        if (!isDynamic(b.rb)) continue; // static/kinematic are not integrated
        if (b.rb->useGravity) b.rb->velocity += gravity * dt;
        b.rb->velocity *= std::max(0.0f, 1.0f - b.rb->linearDamping * dt);
        b.tr->position = b.tr->position + b.rb->velocity * dt;
    }

    // Refresh shape positions after integration, then resolve contacts.
    scene.updateTransforms();
    for (BodyRec& b : bodies) b.shape = makeShape(scene, b.e);

    // Pair contacts.
    for (size_t i = 0; i < bodies.size(); ++i) {
        for (size_t j = i + 1; j < bodies.size(); ++j) {
            BodyRec& A = bodies[i];
            BodyRec& B = bodies[j];
            Contact c;
            if (!contactBetween(A.shape, B.shape, c)) continue;
            ++contactCount;

            bool trigger = A.col->trigger || B.col->trigger;
            events.push_back({A.e, B.e, c.point, c.normal, trigger});
            if (trigger) continue;

            float invA = isDynamic(A.rb) && A.rb->mass > 0 ? 1.0f / A.rb->mass : 0;
            float invB = isDynamic(B.rb) && B.rb->mass > 0 ? 1.0f / B.rb->mass : 0;
            float invSum = invA + invB;
            if (invSum <= 0) continue;

            // Positional correction.
            const float percent = 0.8f, slop = 0.01f;
            float corr = std::max(c.depth - slop, 0.0f) / invSum * percent;
            A.tr->position = A.tr->position + c.normal * (corr * invA);
            B.tr->position = B.tr->position - c.normal * (corr * invB);

            // Impulse along normal.
            Vec3 rel = velOf(A.rb) - velOf(B.rb);
            float vn = Vec3::dot(rel, c.normal);
            if (vn < 0) {
                float restA = A.rb ? A.rb->restitution : 0.1f;
                float restB = B.rb ? B.rb->restitution : 0.1f;
                float fricA = A.rb ? A.rb->friction : 0.6f;
                float fricB = B.rb ? B.rb->friction : 0.6f;
                float e = std::min(restA, restB);
                float jimp = -(1 + e) * vn / invSum;
                Vec3 impulse = c.normal * jimp;
                if (isDynamic(A.rb)) A.rb->velocity = A.rb->velocity + impulse * invA;
                if (isDynamic(B.rb)) B.rb->velocity = B.rb->velocity - impulse * invB;

                // Simple friction on the tangent.
                Vec3 rel2 = velOf(A.rb) - velOf(B.rb);
                Vec3 tangent = rel2 - c.normal * Vec3::dot(rel2, c.normal);
                if (tangent.lengthSq() > 1e-8f) {
                    tangent = tangent.normalized();
                    float jt = -Vec3::dot(rel2, tangent) / invSum;
                    float mu = std::sqrt(fricA * fricB);
                    jt = clampv(jt, -jimp * mu, jimp * mu);
                    Vec3 fimp = tangent * jt;
                    if (isDynamic(A.rb)) A.rb->velocity = A.rb->velocity + fimp * invA;
                    if (isDynamic(B.rb)) B.rb->velocity = B.rb->velocity - fimp * invB;
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Physics2D
// ---------------------------------------------------------------------------
void Physics2D::step(Scene& scene, float dt) {
    struct B { Entity e; Transform* tr; RigidBody* rb; Collider* col; Vec2 half; float radius; bool circle; };
    std::vector<B> bs;
    for (Entity e : scene.registry.allEntities()) {
        auto* tr = scene.registry.get<Transform>(e);
        auto* rb = scene.registry.get<RigidBody>(e);
        auto* col = scene.registry.get<Collider>(e);
        if (!tr || !col) continue; // collider-only entities are static in 2D too
        B b; b.e=e; b.tr=tr; b.rb=rb; b.col=col; b.circle = col->shape == 1;
        b.half = {col->halfExtents.x * tr->scale.x, col->halfExtents.y * tr->scale.y};
        b.radius = col->radius * std::max(tr->scale.x, tr->scale.y);
        bs.push_back(b);
    }
    bodyCount = (int)bs.size();

    for (B& b : bs) {
        if (!b.rb || b.rb->bodyType != 1) continue;
        Vec3 v = b.rb->velocity;
        v.y += gravity.y * dt;
        v.x *= (1 - b.rb->linearDamping * dt);
        b.rb->velocity = v;
        b.tr->position.x += v.x * dt;
        b.tr->position.y += v.y * dt;
    }

    // Pair collisions (circle/AABB, AABB/AABB) in XY.
    for (size_t i = 0; i < bs.size(); ++i)
        for (size_t j = i + 1; j < bs.size(); ++j) {
            B& A = bs[i]; B& Bb = bs[j];
            Vec2 pa{A.tr->position.x, A.tr->position.y};
            Vec2 pb{Bb.tr->position.x, Bb.tr->position.y};
            Vec2 n{0, 1};
            float depth = 0;
            bool hit = false;
            if (A.circle && Bb.circle) {
                Vec2 d = pa - pb; float dist = d.length();
                float rr = A.radius + Bb.radius;
                if (dist < rr && dist > 1e-6f) { hit = true; n = d / dist; depth = rr - dist; }
            } else if (!A.circle && !Bb.circle) {
                float ax0=pa.x-A.half.x, ax1=pa.x+A.half.x, ay0=pa.y-A.half.y, ay1=pa.y+A.half.y;
                float bx0=pb.x-Bb.half.x, bx1=pb.x+Bb.half.x, by0=pb.y-Bb.half.y, by1=pb.y+Bb.half.y;
                if (ax1 > bx0 && ax0 < bx1 && ay1 > by0 && ay0 < by1) {
                    float ox = std::min(ax1-bx0, bx1-ax0), oy = std::min(ay1-by0, by1-ay0);
                    hit = true;
                    if (ox < oy) { n = {pa.x >= pb.x ? 1.f : -1.f, 0}; depth = ox; }
                    else { n = {0, pa.y >= pb.y ? 1.f : -1.f}; depth = oy; }
                }
            } else {
                B& c = A.circle ? A : Bb;
                B& box = A.circle ? Bb : A;
                Vec2 cc{c.tr->position.x, c.tr->position.y};
                Vec2 bc{box.tr->position.x, box.tr->position.y};
                Vec2 q{clampv(cc.x, bc.x-box.half.x, bc.x+box.half.x),
                       clampv(cc.y, bc.y-box.half.y, bc.y+box.half.y)};
                Vec2 d = cc - q; float dist = d.length();
                if (dist < c.radius) {
                    hit = true;
                    n = dist > 1e-6f ? d / dist : Vec2{0, 1};
                    depth = c.radius - dist;
                    if (&c == &Bb) n = n * -1.0f; // normal A->B consistency not critical
                }
            }
            if (!hit) continue;
            float invA = A.rb && A.rb->bodyType == 1 ? 1.f / std::max(.01f, A.rb->mass) : 0;
            float invB = Bb.rb && Bb.rb->bodyType == 1 ? 1.f / std::max(.01f, Bb.rb->mass) : 0;
            float sum = invA + invB;
            if (sum <= 0) continue;
            Vec2 corr = n * (depth * 0.8f / sum);
            A.tr->position.x += corr.x * invA; A.tr->position.y += corr.y * invA;
            Bb.tr->position.x -= corr.x * invB; Bb.tr->position.y -= corr.y * invB;

            // Velocity impulse + friction so bodies settle instead of
            // accumulating gravity through the contact.
            auto vel2 = [](RigidBody* rb) { return rb && rb->bodyType == 1 ? Vec2{rb->velocity.x, rb->velocity.y} : Vec2{}; };
            Vec2 rel = vel2(A.rb) - vel2(Bb.rb);
            float vn = rel.x * n.x + rel.y * n.y;
            if (vn < 0) {
                float e = std::min(A.rb ? A.rb->restitution : 0.f, Bb.rb ? Bb.rb->restitution : 0.f);
                float jimp = -(1 + e) * vn / sum;
                Vec2 imp = n * jimp;
                if (A.rb && A.rb->bodyType == 1) { A.rb->velocity.x += imp.x * invA; A.rb->velocity.y += imp.y * invA; }
                if (Bb.rb && Bb.rb->bodyType == 1) { Bb.rb->velocity.x -= imp.x * invB; Bb.rb->velocity.y -= imp.y * invB; }
                Vec2 rel2 = vel2(A.rb) - vel2(Bb.rb);
                float vt = rel2.x * -n.y + rel2.y * n.x;
                Vec2 tangent{-n.y, n.x};
                float mu = std::sqrt((A.rb ? A.rb->friction : .6f) * (Bb.rb ? Bb.rb->friction : .6f));
                float jt = clampv(-vt / sum, -jimp * mu, jimp * mu);
                Vec2 fimp = tangent * jt;
                if (A.rb && A.rb->bodyType == 1) { A.rb->velocity.x += fimp.x * invA; A.rb->velocity.y += fimp.y * invA; }
                if (Bb.rb && Bb.rb->bodyType == 1) { Bb.rb->velocity.x -= fimp.x * invB; Bb.rb->velocity.y -= fimp.y * invB; }
            }
        }

    // Distance joints.
    for (Joint2D& j : joints) {
        auto* ta = scene.registry.get<Transform>(j.a);
        auto* tb = scene.registry.get<Transform>(j.b);
        if (!ta || !tb) continue;
        Vec2 d{tb->position.x - ta->position.x, tb->position.y - ta->position.y};
        float dist = d.length();
        if (dist < 1e-5f) continue;
        float diff = (dist - j.length) / dist * j.stiffness;
        Vec2 off = d * (diff * 0.5f);
        ta->position.x += off.x; ta->position.y += off.y;
        tb->position.x -= off.x; tb->position.y -= off.y;
    }
}

bool Physics2D::raycast(Scene& scene, const Vec2& origin, const Vec2& dirIn, float maxDistance,
                        Vec2& point, Entity& hitEntity) const {
    Vec2 dir = dirIn.normalized();
    float best = maxDistance;
    bool found = false;
    for (Entity e : scene.registry.allEntities()) {
        auto* col = scene.registry.get<Collider>(e);
        auto* tr = scene.registry.get<Transform>(e);
        if (!col || !tr) continue;
        Vec2 c{tr->position.x + col->center.x, tr->position.y + col->center.y};
        float t = 1e30f;
        if (col->shape == 1) {
            Vec2 oc = origin - c;
            float b = oc.x*dir.x + oc.y*dir.y;
            float cc = oc.x*oc.x + oc.y*oc.y - col->radius*col->radius;
            float disc = b*b - cc;
            if (disc < 0) continue;
            t = -b - std::sqrt(disc);
            if (t < 0) t = -b + std::sqrt(disc);
        } else {
            Vec2 h{col->halfExtents.x * tr->scale.x, col->halfExtents.y * tr->scale.y};
            Vec2 mn = c - h, mx = c + h;
            float tmin = 0, tmax = 1e30f;
            bool ok = true;
            for (int i = 0; i < 2; ++i) {
                float o = i == 0 ? origin.x : origin.y;
                float d = i == 0 ? dir.x : dir.y;
                float lo = i == 0 ? mn.x : mn.y, hi = i == 0 ? mx.x : mx.y;
                if (std::abs(d) < 1e-9f) { if (o < lo || o > hi) { ok = false; break; } }
                else {
                    float t1 = (lo-o)/d, t2 = (hi-o)/d;
                    if (t1 > t2) std::swap(t1,t2);
                    tmin = std::max(tmin,t1); tmax = std::min(tmax,t2);
                    if (tmin > tmax) { ok=false; break; }
                }
            }
            if (ok) t = tmin;
        }
        if (t >= 0 && t < best) {
            best = t; found = true; hitEntity = e;
            point = {origin.x + dir.x*t, origin.y + dir.y*t};
        }
    }
    return found;
}

} // namespace xem
