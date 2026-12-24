import camera;

static const float3 positions[8] = {
    float3(-0.5,  0.5,  0.5),
    float3( 0.5,  0.5,  0.5),
    float3( 0.5, -0.5,  0.5),
    float3(-0.5, -0.5,  0.5),
    float3(-0.5,  0.5, -0.5),
    float3( 0.5,  0.5, -0.5),
    float3( 0.5, -0.5, -0.5),
    float3(-0.5, -0.5, -0.5)
};

static const float3 faceColors[6] = {
    float3(0.9, 0.2, 0.2),
    float3(0.2, 0.7, 0.3),
    float3(0.2, 0.4, 0.9),
    float3(0.9, 0.5, 0.1),
    float3(0.9, 0.8, 0.2),
    float3(0.6, 0.3, 0.8)
};

static const uint cornerIndices[36] = {
    0, 1, 2, 0, 2, 3, // front
    1, 5, 6, 1, 6, 2, // right
    5, 4, 7, 5, 7, 6, // back
    4, 0, 3, 4, 3, 7, // left
    4, 5, 1, 4, 1, 0, // top
    3, 2, 6, 3, 6, 7  // bottom
};

struct VertexOutput
{
    float4 position : SV_Position;
    float3 color : COLOR0;
};

[shader("vertex")]
VertexOutput vertMain(uint vertexIndex : SV_VertexID)
{
    uint corner = cornerIndices[vertexIndex];
    VertexOutput output;
    output.position = worldToClip(positions[corner]);
    output.color = faceColors[vertexIndex / 6];
    return output;
}

[shader("fragment")]
float4 fragMain(VertexOutput input) : SV_Target0
{
    return float4(input.color, 1.0);
}
