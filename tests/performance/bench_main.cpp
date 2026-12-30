#include "core/Common.h"
#include "core/Math.h"
#include "core/Json.h"
#include "ecs/Registry.h"
#include "scene/Scene.h"
#include "physics/Physics.h"
#include "render/Renderer.h"
#include "worldgen/WorldGen.h"
#include <iostream>

using namespace xem;

static double secs(u64 a, u64 b) { return (b-a)/1'000'000.0; }

int main() {
    JVal out = JVal::object();

    {
        u64 t0=nowMicros();
        Registry r;
        std::vector<Entity> es;
        for(int i=0;i<100000;++i){ Entity e=r.create(); r.add<Transform>(e); r.add<HealthComp>(e); es.push_back(e); }
        volatile float sink=0;
        for(Entity e:es){ auto* h=r.get<HealthComp>(e); h->current += 1; sink += h->current; }
        for(size_t i=0;i<es.size();i+=2) r.destroy(es[i]);
        out.set("ecs_100k_create_query_destroy_s", secs(t0,nowMicros()));
        std::cout << "ecs sink=" << sink << " alive=" << r.entityCount() << "\n";
    }

    {
        Scene s;
        Entity ground=s.createEntity("Ground");
        if(auto*t=s.registry.get<Transform>(ground)){t->position={0,-.5f,0}; t->scale={100,1,100};}
        auto& gc=s.registry.add<Collider>(ground); gc.halfExtents={.5f,.5f,.5f};
        Rng rng(1);
        for(int i=0;i<300;++i){
            Entity e=s.createEntity("Body");
            if(auto*t=s.registry.get<Transform>(e)) t->position={rng.range(-20,20), rng.range(2,15), rng.range(-20,20)};
            auto& c=s.registry.add<Collider>(e); c.shape=1; c.radius=.5f;
            auto& rb=s.registry.add<RigidBody>(e); rb.restitution=.1f;
        }
        PhysicsWorld pw; u64 t0=nowMicros();
        for(int f=0;f<300;++f) pw.step(s,1/60.f);
        out.set("physics_300_bodies_300_steps_s", secs(t0,nowMicros()));
        out.set("physics_contacts", pw.contactCount);
        std::cout << "physics bodies=" << pw.bodyCount << " contacts=" << pw.contactCount << "\n";
    }

    {
        Scene s;
        Entity cam=s.createEntity("Camera"); s.registry.add<CameraComp>(cam);
        if(auto*t=s.registry.get<Transform>(cam)){t->position={0,8,18}; t->rotation={-rad(30),0,0};}
        Entity sun=s.createEntity("Sun"); auto& l=s.registry.add<LightComp>(sun); l.castShadow=true;
        if(auto*t=s.registry.get<Transform>(sun)) t->rotation={rad(55),rad(-35),0};
        Rng rng(4);
        for(int i=0;i<200;++i){
            Entity e=s.createEntity("Cube");
            if(auto*t=s.registry.get<Transform>(e)) t->position={rng.range(-18,18),rng.range(.5f,6),rng.range(-10,18)};
            auto& mr=s.registry.add<MeshRenderer>(e); mr.mesh = i%3==0?"sphere":i%3==1?"cube":"cone"; mr.material="player";
        }
        Renderer renderer; renderer.setResolution(640,360); renderer.setQuality(2);
        u64 t0=nowMicros();
        for(int f=0;f<20;++f) renderer.render(s);
        double total=secs(t0,nowMicros());
        out.set("render_200_objects_20_frames_s", total);
        out.set("render_frame_ms", total*1000/20);
        out.set("render_draw_calls", renderer.stats.drawCalls);
        out.set("render_triangles", renderer.stats.triangles);
    }

    {
        std::string text = "{\"entity\":1,\"position\":[1,2,3],\"health\":100}";
        JVal arr = JVal::array();
        for(int i=0;i<5000;++i) arr.push(JVal::parseOr(text));
        std::string big = arr.dumpCompact();
        u64 t0=nowMicros(); long total=0;
        for(int i=0;i<20;++i){ auto r=JVal::parse(big); if(r) total += (long)r.value.a.size(); }
        out.set("json_parse_100k_docs_s", secs(t0,nowMicros()));
        out.set("json_docs_parsed", (int64_t)total);
        std::cout << "json total=" << total << "\n";
    }

    {
        GenConfig cfg; cfg.seed=123; cfg.mode="field"; cfg.density=48;
        Scene s; u64 t0=nowMicros(); auto gr=WorldGenerator::generate(s,cfg,"assets");
        out.set("worldgen_field_s", secs(t0,nowMicros()));
        out.set("worldgen_entities", gr.entities);
    }

    std::cout << out.dump(2) << "\n";
    return 0;
}
