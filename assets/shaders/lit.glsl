#version 450

/**
 * @file lit.glsl
 * @brief Unified Blinn-Phong Lit Shading Pipeline for the Dissertation Benchmark Matrix.
 *
 * Supports dual-stage compilation across all four evaluation pipelines:
 *  1. Traditional Push Constants   (-DUSE_PUSH_CONSTANTS)
 *  2. Traditional Dynamic UBO      (default traditional)
 *  3. Traditional Instancing       (-DUSE_INSTANCING)
 *  4. Modern Bindless BDA          (-DUSE_BINDLESS)
 *
 * Stage selection via preprocessor macros:
 *  - VERTEX_SHADER   : Compiles the vertex transformation and TBN construction stage.
 *  - FRAGMENT_SHADER : Compiles the Blinn-Phong material evaluation and lighting stage.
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
layout(location = 0) out vec3 fragWorldPos;
layout(location = 1) out vec2 fragTexCoord;
layout(location = 2) out mat3 fragTBN;

#ifdef USE_BINDLESS
layout(location = 5) flat out uint fragInstanceIndex;
#endif

// --- Set 0: Global Frame State (Shared across all rendering passes) ---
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
    vec3 inNormal   = vec3(pc.vertexBuffer.data[baseIndex + 3], pc.vertexBuffer.data[baseIndex + 4], pc.vertexBuffer.data[baseIndex + 5]);
    vec3 inTangent  = vec3(pc.vertexBuffer.data[baseIndex + 6], pc.vertexBuffer.data[baseIndex + 7], pc.vertexBuffer.data[baseIndex + 8]);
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

    // World position and clip-space projection
    vec4 worldPos = currentModel * vec4(inPosition, 1.0);
    fragWorldPos  = worldPos.xyz;
    gl_Position   = global.projectionMatrix * global.viewMatrix * worldPos;
    fragTexCoord  = inTexCoord;

    // Normal matrix computation: invert the upper-left 3x3 block for efficient affine transformation
    mat3 normalMatrix = inverse(transpose(mat3(currentModel)));
    vec3 N            = (length(inNormal) > 0.001) ? normalize(normalMatrix * inNormal) : vec3(0.0, 1.0, 0.0);
    vec3 unnormT      = normalMatrix * inTangent;

    // Gram-Schmidt orthogonalization with fallback for degenerate tangents
    vec3 T;
    if (length(unnormT) > 0.001) {
        T = normalize(unnormT - dot(unnormT, N) * N);
    } else {
        vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        T = normalize(cross(up, N));
    }
    vec3 B = cross(N, T);

    fragTBN = mat3(T, B, N);
}

#endif // VERTEX_SHADER

// ==============================================================================
// FRAGMENT SHADER STAGE
// ==============================================================================
#if defined(FRAGMENT_SHADER)

// --- Fragment Stage Inputs ---
layout(location = 0) in vec3 fragWorldPos;
layout(location = 1) in vec2 fragTexCoord;
layout(location = 2) in mat3 fragTBN;

#ifdef USE_BINDLESS
layout(location = 5) flat in uint fragInstanceIndex;
#endif

// --- Fragment Stage Outputs ---
layout(location = 0) out vec4 outColor;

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
    // Traditional Pipeline: Dedicated Material Uniform Buffer & Samplers (Set 2)
    // --------------------------------------------------------------------------
    layout(set = 2, binding = 0) uniform PerMaterialBuffer {
        vec4 diffuseColor;
        vec4 specularColor; // Alpha channel encodes specular exponent
        vec2 tiling;
        vec2 offset;
    } material;

    layout(set = 2, binding = 1) uniform sampler2D albedoMap;
    layout(set = 2, binding = 2) uniform sampler2D normalMap;
#endif

void main() {
#ifdef USE_BINDLESS
    // Direct BDA instance read + dynamic descriptor indexing
    InstanceData inst  = pc.instanceBuffer.instances[fragInstanceIndex];
    vec2 currentTiling = (inst.tiling.x == 0.0 && inst.tiling.y == 0.0) ? vec2(1.0) : inst.tiling;
    vec2 uvCoord       = fragTexCoord * currentTiling + inst.offset;

    vec4 texColor      = texture(bindlessTextures[nonuniformEXT(inst.albedoIndex)], uvCoord);
    vec3 normalSample  = texture(bindlessTextures[nonuniformEXT(inst.normalIndex)], uvCoord).rgb;
    vec4 diffCol       = inst.diffuseColor;
    vec4 specCol       = inst.specularColor;
#else
    // Traditional bound material uniform and texture units
    vec2 currentTiling = (material.tiling.x == 0.0 && material.tiling.y == 0.0) ? vec2(1.0) : material.tiling;
    vec2 uvCoord       = fragTexCoord * currentTiling + material.offset;

    vec4 texColor      = texture(albedoMap, uvCoord);
    vec3 normalSample  = texture(normalMap, uvCoord).rgb;
    vec4 diffCol       = material.diffuseColor;
    vec4 specCol       = material.specularColor;
#endif

    // Unpack normal from tangent space [0, 1] to [-1, 1]
    normalSample = normalSample * 2.0 - 1.0;
    vec3 N = normalize(fragTBN * normalSample);

    // Illumination vectors (World Space)
    vec3 L = normalize(-global.lightDirection.xyz);
    vec3 V = normalize(global.inverseViewMatrix[3].xyz - fragWorldPos);
    vec3 H = normalize(L + V);

    // Ambient component
    vec3 ambient = global.ambientLightColor.rgb * global.ambientLightColor.a;

    // Diffuse component (Lambertian)
    float diff   = max(dot(N, L), 0.0);
    vec3 diffuse = diff * global.lightColor.rgb * global.lightColor.a;

    // Specular component (Blinn-Phong)
    float specPower = specCol.a > 0.0 ? specCol.a : 32.0;
    float spec      = (diff > 0.0) ? pow(max(dot(N, H), 0.0), specPower) : 0.0;
    vec3 specular   = spec * specCol.rgb * global.lightColor.rgb * global.lightColor.a;

    // Composite final lit color
    vec3 lighting = (ambient + diffuse + specular) * texColor.rgb * diffCol.rgb;
    outColor      = vec4(lighting, texColor.a * diffCol.a);
}

#endif // FRAGMENT_SHADER
