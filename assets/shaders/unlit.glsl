#version 450

/**
 * @file unlit.glsl
 * @brief Light-Invariant (Unlit) Shading Pipeline for the Dissertation Benchmark Matrix.
 *
 * Evaluates textured or tinted geometry without illumination arithmetic or normal mapping.
 * Operates as a critical empirical baseline in the dissertation evaluation matrix to isolate
 * host CPU draw recording and GPU command processor bottlenecks from fragment shader ALU load.
 *
 * Supports dual-stage compilation across all four evaluation pipelines:
 *  1. Traditional Push Constants   (-DUSE_PUSH_CONSTANTS)
 *  2. Traditional Dynamic UBO      (default traditional)
 *  3. Traditional Instancing       (-DUSE_INSTANCING)
 *  4. Modern Bindless BDA          (-DUSE_BINDLESS)
 *
 * Stage selection via preprocessor macros:
 *  - VERTEX_SHADER   : Compiles the vertex transformation and UV pass-through stage.
 *  - FRAGMENT_SHADER : Compiles the direct albedo sampling and tint evaluation stage.
 */

// ==============================================================================
// VERTEX SHADER STAGE
// ==============================================================================
#if defined(VERTEX_SHADER)

// --- Traditional Vertex Attributes (Slot 0..3) ---
#ifndef USE_BINDLESS
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inTangent;
layout(location = 3) in vec2 inTexCoord;
#endif

// --- Vertex Stage Outputs / Interpolators ---
layout(location = 0) out vec2 fragTexCoord;

#ifdef USE_BINDLESS
layout(location = 1) flat out uint fragInstanceIndex;
#endif

// --- Set 0: Global Frame State ---
layout(set = 0, binding = 0) uniform PerPassBuffer {
    mat4 viewMatrix;
    mat4 projectionMatrix;
    mat4 inverseViewMatrix;
    mat4 inverseProjectionMatrix;
    vec4 lightColor;
    vec4 lightDirection;
    vec4 ambientLightColor;
    vec2 resolution;
    vec2 inverseResolution;
} global;

#ifdef USE_BINDLESS
    // --------------------------------------------------------------------------
    // Bindless Pipeline: Buffer Device Address (BDA) via 64-bit Pointers
    // --------------------------------------------------------------------------
    #extension GL_EXT_buffer_reference : require

    struct InstanceData {
        mat4 modelMatrix;
        vec4 diffuseColor;
        vec4 specularColor;
        vec2 tiling;
        vec2 offset;
        uint albedoIndex;
        uint normalIndex;
        uint flags;
        uint pad;
    };

    layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer InstanceBuffer {
        InstanceData instances[];
    };

    layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer VertexBuffer {
        float data[];
    };

    layout(push_constant) uniform PushConsts {
        InstanceBuffer instanceBuffer;
        VertexBuffer   vertexBuffer;
        uint           objectIndex;
        uint           padding;
    } pc;
#else
    // --------------------------------------------------------------------------
    // Traditional Pipeline: Descriptors and Push Constants
    // --------------------------------------------------------------------------
    #ifdef USE_INSTANCING
        layout(set = 1, binding = 0) uniform PerObjectBuffer { mat4 models[512]; } object;
    #elif defined(USE_PUSH_CONSTANTS)
        layout(push_constant) uniform PushConsts { mat4 model; } pc;
    #else
        layout(set = 1, binding = 0) uniform PerObjectBuffer { mat4 model; } object;
    #endif
#endif

void main() {
#ifdef USE_BINDLESS
    // Direct BDA memory dereferencing for instance transform
    InstanceData inst = pc.instanceBuffer.instances[gl_InstanceIndex];
    mat4 currentModel = inst.modelMatrix;
    fragInstanceIndex = gl_InstanceIndex;

    // Manual BDA vertex pulling from raw 48-byte interleaved vertex buffer:
    // [0..2: pos (12B)] [3..5: normal (12B)] [6..8: tangent (12B)] [9..10: uv (8B)] [11: pad (4B)]
    uint vid       = gl_VertexIndex;
    uint baseIndex = vid * 12;

    vec3 inPosition = vec3(pc.vertexBuffer.data[baseIndex + 0], pc.vertexBuffer.data[baseIndex + 1], pc.vertexBuffer.data[baseIndex + 2]);
    vec2 inTexCoord = vec2(pc.vertexBuffer.data[baseIndex + 9], pc.vertexBuffer.data[baseIndex + 10]);
#else
    #ifdef USE_INSTANCING
        mat4 currentModel = object.models[gl_InstanceIndex];
    #elif defined(USE_PUSH_CONSTANTS)
        mat4 currentModel = pc.model;
    #else
        mat4 currentModel = object.model;
    #endif
#endif

    // Transform vertex position directly to clip space
    vec4 worldPos = currentModel * vec4(inPosition, 1.0);
    gl_Position   = global.projectionMatrix * global.viewMatrix * worldPos;
    fragTexCoord  = inTexCoord;
}

#endif // VERTEX_SHADER

// ==============================================================================
// FRAGMENT SHADER STAGE
// ==============================================================================
#if defined(FRAGMENT_SHADER)

// --- Fragment Stage Inputs ---
layout(location = 0) in vec2 fragTexCoord;

#ifdef USE_BINDLESS
layout(location = 1) flat in uint fragInstanceIndex;
#endif

// --- Fragment Stage Outputs ---
layout(location = 0) out vec4 outColor;

#ifdef USE_BINDLESS
    // --------------------------------------------------------------------------
    // Bindless Pipeline: BDA Instance Dereferencing & Descriptor Indexing
    // --------------------------------------------------------------------------
    #extension GL_EXT_buffer_reference : require
    #extension GL_EXT_nonuniform_qualifier : require

    struct InstanceData {
        mat4 modelMatrix;
        vec4 diffuseColor;
        vec4 specularColor;
        vec2 tiling;
        vec2 offset;
        uint albedoIndex;
        uint normalIndex;
        uint flags;
        uint pad;
    };

    layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer InstanceBuffer {
        InstanceData instances[];
    };

    layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer VertexBuffer {
        float data[];
    };

    layout(push_constant) uniform PushConsts {
        InstanceBuffer instanceBuffer;
        VertexBuffer   vertexBuffer;
        uint           objectIndex;
        uint           padding;
    } pc;

    // Unbounded bindless texture array
    layout(set = 1, binding = 0) uniform sampler2D bindlessTextures[];
#else
    // --------------------------------------------------------------------------
    // Traditional Pipeline: Dedicated Unlit Material Uniform Buffer & Sampler
    // --------------------------------------------------------------------------
    layout(set = 2, binding = 0) uniform PerMaterialBuffer {
        vec4 color;
        vec2 tiling;
        vec2 offset;
    } material;

    layout(set = 2, binding = 1) uniform sampler2D albedoMap;
#endif

void main() {
#ifdef USE_BINDLESS
    // Direct BDA instance read + dynamic descriptor indexing
    InstanceData inst  = pc.instanceBuffer.instances[fragInstanceIndex];
    vec2 currentTiling = (inst.tiling.x == 0.0 && inst.tiling.y == 0.0) ? vec2(1.0) : inst.tiling;
    vec2 uvCoord       = fragTexCoord * currentTiling + inst.offset;

    vec4 texColor      = texture(bindlessTextures[nonuniformEXT(inst.albedoIndex)], uvCoord);
    vec3 finalColor    = texColor.rgb * inst.diffuseColor.rgb;
    outColor           = vec4(finalColor, texColor.a * inst.diffuseColor.a);
#else
    // Traditional bound material uniform and texture unit
    vec2 currentTiling = (material.tiling.x == 0.0 && material.tiling.y == 0.0) ? vec2(1.0) : material.tiling;
    vec2 uvCoord       = fragTexCoord * currentTiling + material.offset;

    vec4 texColor      = texture(albedoMap, uvCoord);
    vec3 finalColor    = texColor.rgb * material.color.rgb;
    outColor           = vec4(finalColor, texColor.a * material.color.a);
#endif
}

#endif // FRAGMENT_SHADER
