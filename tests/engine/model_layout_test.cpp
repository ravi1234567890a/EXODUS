// The model loader cannot depend on the renderer, so this checks that their vertex layouts still agree.
#include "assets/model.h"
#include "shared/scene.h"

#include <doctest.h>

#include <cstddef>

using exo::ModelVertex;
using Vertex = exo::shader::Vertex;

static_assert(sizeof(ModelVertex) == sizeof(Vertex));
static_assert(offsetof(ModelVertex, position) == offsetof(Vertex, position));
static_assert(offsetof(ModelVertex, normal) == offsetof(Vertex, normal));
static_assert(offsetof(ModelVertex, uv) == offsetof(Vertex, uv));
static_assert(offsetof(ModelVertex, tangent) == offsetof(Vertex, tangent));
static_assert(offsetof(ModelVertex, color) == offsetof(Vertex, color));
