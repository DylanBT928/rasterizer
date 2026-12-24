import camera;

static const float2 positions[4] = {
    float2(-0.5, 0.5),
    float2(0.5, 0.5),
    float2(0.5, -0.5),
    float2(-0.5, -0.5)
};

static const float3 colors[4] = {
    float3(1.0, 0.0, 0.0),
    float3(0.0, 1.0, 0.0),
    float3(0.0, 0.0, 1.0),
    float3(1.0, 1.0, 1.0)
};

static const uint cornerIndices[6] = { 0, 1, 2, 0, 2, 3 };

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
    output.position = worldToClip(float3(positions[corner], 0.0));
    output.color = colors[corner];
    return output;
}

[shader("fragment")]
float4 fragMain(VertexOutput input) : SV_Target0
{
    return float4(input.color, 1.0);
}
