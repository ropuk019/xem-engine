#include "Test.h"
#include "physics/Physics.h"
#include "nav/Nav.h"
#include "anim/Anim.h"
#include "ai/BehaviorTree.h"
#include "render/Renderer.h"
#include "scripting/LuaEngine.h"
#include "worldgen/WorldGen.h"
#include <unordered_set>

extern "C" {
#include "lua.h"
}

using namespace xem;

TEST_CASE(physics_dynamic_body_lands) {
    Scene s;
    Entity ground=s.createEntity("Ground");
    if(auto*t=s.registry.get<Transform>(ground)){t->position={0,-.5f,0}; t->scale={20,1,20};}
    auto& gc=s.registry.add<Collider>(ground); gc.halfExtents={.5f,.5f,.5f};
    Entity ball=s.createEntity("Ball");
    if(auto*t=s.registry.get<Transform>(ball)) t->position={0,3,0};
    auto& bc=s.registry.add<Collider>(ball); bc.shape=1; bc.radius=.5f;
    auto& rb=s.registry.add<RigidBody>(ball); rb.mass=1; rb.restitution=0;
    PhysicsWorld pw;
    for(int i=0;i<240;++i){ pw.step(s,1/60.f); s.updateTransforms(); }
    Vec3 p=s.worldPosition(ball);
    CHECK(p.y>.35f && p.y<.75f);
    CHECK(pw.contactCount>0 || std::abs(rb.velocity.y)<.2f);
}

TEST_CASE(character_controller_moves_and_jumps) {
    Scene s;
    Entity ground=s.createEntity("Ground");
    if(auto*t=s.registry.get<Transform>(ground)){t->position={0,-.5f,0}; t->scale={20,1,20};}
    auto& gc=s.registry.add<Collider>(ground); gc.halfExtents={.5f,.5f,.5f};
    Entity player=s.createEntity("Player");
    if(auto*t=s.registry.get<Transform>(player)) t->position={0,0,0};
    auto& cc=s.registry.add<CharacterControllerComp>(player); cc.moveSpeed=4; cc.jumpSpeed=7;
    PhysicsWorld pw;
    for(int i=0;i<30;++i) pw.moveCharacter(s,player,{1,0,0},false,1/60.f);
    Vec3 p=s.registry.get<Transform>(player)->position;
    CHECK(p.x>1.5f);
    CHECK(cc.grounded || p.y<.1f);
    pw.moveCharacter(s,player,{0,0,0},true,1/60.f);
    CHECK(s.registry.get<Transform>(player)->position.y>0.05f);
}

TEST_CASE(physics_raycast_and_2d) {
    Scene s;
    Entity boxE=s.createEntity("Target");
    if(auto*t=s.registry.get<Transform>(boxE)) t->position={5,0,0};
    auto& c=s.registry.add<Collider>(boxE); c.halfExtents={.5f,.5f,.5f};
    PhysicsWorld pw;
    RayHit hit=pw.raycast(s,{0,0,0},{1,0,0},20);
    CHECK(hit.hit); CHECK_NEAR(hit.distance,4.5f);

    Scene s2;
    Entity floor=s2.createEntity("Floor");
    if(auto*t=s2.registry.get<Transform>(floor)){t->position={0,-.5f,0}; t->scale={20,1,1};}
    auto& fc=s2.registry.add<Collider>(floor); fc.halfExtents={.5f,.5f,.5f};
    Entity ball=s2.createEntity("Ball2D");
    if(auto*t=s2.registry.get<Transform>(ball)) t->position={0,3,0};
    auto& bc=s2.registry.add<Collider>(ball); bc.shape=1; bc.radius=.5f;
    s2.registry.add<RigidBody>(ball);
    Physics2D p2;
    for(int i=0;i<180;++i) p2.step(s2,1/60.f);
    auto* bt=s2.registry.get<Transform>(ball);
    CHECK(bt->position.y>.3f && bt->position.y<.8f);
}

TEST_CASE(nav_astar_finds_detour) {
    GridNav nav; nav.configure({0,0,0},11,11,1);
    // Cell centers run -5..5. Wall at cell x=5 (world x=0), z=1..9, gaps at edges.
    for(int z=1;z<=9;++z) nav.setBlocked(5,z,true);
    auto path=nav.findPath({-5,0,0},{5,0,0});
    CHECK(path.size()>=3);
    if(!path.empty()){
        CHECK_NEAR(path.back().x,5);
        CHECK_NEAR(path.back().z,0);
        for(auto&p:path) CHECK(!nav.isBlockedCell((int)std::floor(p.x-nav.origin.x),(int)std::floor(p.z-nav.origin.z)));
    }
    GridNav sealed; sealed.configure({0,0,0},11,11,1);
    for(int z=0;z<11;++z) sealed.setBlocked(5,z,true);
    CHECK(sealed.findPath({-5,0,0},{5,0,0}).empty());
}

TEST_CASE(animation_and_state_machine) {
    std::vector<AnimClip> clips=parseAnimClips(JVal::parseOr(R"([{"name":"move","length":1,"loop":true,"tracks":[{"target":"Hero","property":"position","keys":[{"t":0,"v":[0,0,0]},{"t":1,"v":[4,0,0]}]}],"events":[{"t":0.5,"name":"step"}]}])"));
    CHECK(clips.size()==1);
    Scene s; Entity e=s.createEntity("Hero");
    auto& anim=s.registry.add<AnimatorComp>(e); anim.clip="move";
    AnimSystem sys;
    for(int i=0;i<30;++i) sys.update(s,clips,1/60.f);
    CHECK(s.registry.get<Transform>(e)->position.x>1.5f);
    CHECK(!sys.events.empty());
    StateMachine sm; sm.addState("idle");
    sm.addTransition({"idle","run","speed",3,false,true,.1f});
    sm.setFloat("speed",2); sm.update(.1f); CHECK(sm.current=="idle");
    sm.setFloat("speed",4); sm.update(.1f); CHECK(sm.current=="run");
    ai::Blackboard bb; bb.setNum("hp",0);
    auto tree=ai::selector("root",{ai::sequence("dead",{ai::condition("dead?",[](ai::Blackboard&b){return b.getNum("hp")<=0;}),ai::action("die",[](ai::Blackboard&,float){return ai::Status::Success;})}),ai::action("alive",[](ai::Blackboard&,float){return ai::Status::Success;})});
    CHECK(tree->tick(bb,.1f)==ai::Status::Success);
    CHECK(bb.getStr("x")=="");
}

TEST_CASE(lua_sandbox_limits) {
    LuaEngine lua(1024*1024);
    CHECK(lua.doString("assert(os == nil, 'os escaped')").success);
    CHECK(lua.doString("assert(io == nil, 'io escaped')").success);
    CHECK(lua.doString("assert(dofile == nil, 'dofile escaped')").success);
    CHECK(!lua.checkSyntax("x = = 1").success);
    lua.setDeadline(20000);
    auto r=lua.doString("while true do end");
    CHECK(!r.success);
    CHECK(lua.timedOut());
    lua.clearDeadline();
    // Memory cap should make massive allocations fail rather than OOM.
    LuaEngine small(128*1024);
    auto m=small.doString("local t={}; for i=1,1000000 do t[i]=string.rep('x',100) end");
    CHECK(!m.success);
}

TEST_CASE(renderer_draws_scene_geometry) {
    Scene s;
    Entity cam=s.createEntity("Camera");
    s.registry.add<CameraComp>(cam);
    if(auto*t=s.registry.get<Transform>(cam)){t->position={0,5,9}; t->rotation={-rad(25),0,0};}
    Entity light=s.createEntity("Sun");
    auto& l=s.registry.add<LightComp>(light); l.castShadow=true; l.intensity=1.5f;
    if(auto*t=s.registry.get<Transform>(light)) t->rotation={rad(55),rad(-35),0};
    Entity cube=s.createEntity("Cube");
    if(auto*t=s.registry.get<Transform>(cube)) t->position={0,0,0};
    auto& mr=s.registry.add<MeshRenderer>(cube); mr.mesh="cube"; mr.material="player";
    Renderer renderer; renderer.setResolution(320,180); renderer.setQuality(1);
    Image& img=renderer.render(s);
    CHECK(renderer.stats.drawCalls>0);
    CHECK(renderer.stats.triangles>=12);
    std::unordered_set<u32> colors;
    for(size_t i=0;i<img.px.size();i+=4) colors.insert(*(u32*)(img.px.data()+i));
    CHECK(colors.size()>20);
}

TEST_CASE(renderer_reference_cube_at_center) {
    Scene s;
    Entity cam=s.createEntity("Camera");
    s.registry.add<CameraComp>(cam);
    if(auto*t=s.registry.get<Transform>(cam)){t->position={0,6,11}; t->rotation={-rad(18),0,0};}
    Entity sun=s.createEntity("Sun");
    auto& l=s.registry.add<LightComp>(sun); l.intensity=1.5f;
    if(auto*t=s.registry.get<Transform>(sun)) t->rotation={-rad(55),0,0};
    Entity ground=s.createEntity("Ground");
    if(auto*t=s.registry.get<Transform>(ground)){t->position={0,-.5f,0}; t->scale={40,1,40};}
    auto& gm=s.registry.add<MeshRenderer>(ground); gm.material="red";
    Entity cube=s.createEntity("RefCube");
    if(auto*t=s.registry.get<Transform>(cube)){t->position={0,1,0}; t->scale={2,2,2};}
    auto& mr=s.registry.add<MeshRenderer>(cube); mr.mesh="cube"; mr.material="player";
    Renderer renderer; renderer.setResolution(640,360); renderer.setQuality(0);
    Image& img=renderer.render(s);
    Vec2 sp;
    bool proj=renderer.project({0,1,0},sp);
    std::cerr << "project cube center=" << proj << " " << sp.x << "," << sp.y
              << " drawCalls=" << renderer.stats.drawCalls << " tris=" << renderer.stats.triangles
              << " culled=" << renderer.stats.entitiesCulled << "\n";
    CHECK(proj);
    Vec4 c=img.getPixel((int)sp.x,(int)sp.y);
    std::cerr << "center pixel=" << c.x << "," << c.y << "," << c.z << "\n";
    // Player-blue cube in front of red ground: blue must dominate. This
    // catches depth-interpolation regressions that let the ground win.
    CHECK(c.z>c.x);
}

TEST_CASE(worldgen_deterministic) {
    Scene a,b;
    GenConfig cfg; cfg.seed=99; cfg.mode="field"; cfg.density=12;
    auto ra=WorldGenerator::generate(a,cfg,"assets");
    auto rb=WorldGenerator::generate(b,cfg,"assets");
    CHECK(ra.entities==rb.entities);
    CHECK(ra.entities>50);
    int compared=0;
    auto ae=a.registry.allEntities(), be=b.registry.allEntities();
    for(size_t i=0;i<std::min(ae.size(),be.size());++i){
        Vec3 pa=a.worldPosition(ae[i]), pb=b.worldPosition(be[i]);
        if(a.registry.getName(ae[i]).rfind("gen_",0)==0){
            CHECK_NEAR(pa.x,pb.x); CHECK_NEAR(pa.y,pb.y); CHECK_NEAR(pa.z,pb.z); ++compared;
        }
    }
    CHECK(compared>30);
}
