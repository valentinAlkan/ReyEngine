// A node cast to what its object is (TypeNode::as<T>): to its own type and its bases, not to others; the same answer
// however often it's asked, in whatever order, and for each node its own (the answers are kept, per node and type).
#include "UnitTest.h"
#include "MeshInstance3D.h"
#include "Light3D.h"
#include "Canvas.h"

using namespace ReyEngine;

int main(){
   auto [mesh, meshNode] = make_node<MeshInstance3D>("mesh");
   auto [light, lightNode] = make_node<PointLight3D>("light");
   auto [plain, plainNode] = make_node<Node3D>("plain");
   for (int pass = 0; pass < 3; pass++) {
      // a mesh: a mesh, a node, drawn; not a light nor a 2D canvas
      CHECK(meshNode->as<MeshInstance3D>() && meshNode->as<MeshInstance3D>().value() == mesh.get());
      CHECK(meshNode->as<Node3D>() && meshNode->as<Node3D>().value() == static_cast<Node3D*>(mesh.get()));
      CHECK(meshNode->as<Internal::Drawable3D>().value() == static_cast<Internal::Drawable3D*>(mesh.get()));
      CHECK(!meshNode->as<Light3D>());
      CHECK(!meshNode->as<Canvas>());
      // a light: a light (a point light), a node; not a mesh
      CHECK(lightNode->as<Light3D>() && lightNode->as<Light3D>().value() == static_cast<Light3D*>(light.get()));
      CHECK(lightNode->as<PointLight3D>().value() == light.get());
      CHECK(!lightNode->as<DirectionalLight3D>());
      CHECK(!lightNode->as<MeshInstance3D>());
      // a plain node: only a node
      CHECK(plainNode->as<Node3D>().value() == plain.get());
      CHECK(!plainNode->as<MeshInstance3D>() && !plainNode->as<Light3D>());
   }
   // a type first asked for after the others (a new key), on a node already asked others
   CHECK(!plainNode->as<PointLight3D>());
   CHECK(lightNode->as<PointLight3D>().value() == light.get());
   // ref<> (through as<>) shares the object
   CHECK(meshNode->ref<Node3D>().get() == static_cast<Node3D*>(mesh.get()));
   return UnitTest::result();
}
