import camera;

[[vk::binding(0, 1)]] Sampler2D colorTexture;

struct Draw
{
    column_major float4x4 world;
};

[[vk::push_constant]] ConstantBuffer<Draw> draw;

struct VertexInput
{
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR0;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] uint textured : TEXCOORD1;
};

struct VertexOutput
{
    float4 position : SV_Position;
    nointerpolation float3 color : COLOR0;
    float3 worldPosition : TEXCOORD0;
    float2 uv : TEXCOORD1;
    nointerpolation uint textured : TEXCOORD2;
};

[shader("vertex")]
VertexOutput vertMain(VertexInput input)
{
    VertexOutput output;
    float4 worldPosition = mul(draw.world, float4(input.position, 1.0));
    output.position = worldToClip(worldPosition);
    output.color = input.color;
    output.worldPosition = worldPosition.xyz;
    output.uv = input.uv;
    output.textured = input.textured;
    return output;
}

[shader("fragment")]
float4 fragMain(VertexOutput input) : SV_Target0
{
    float3 normal = cross(ddy(input.worldPosition), ddx(input.worldPosition));
    // compute gradients before branching so mixed textured and untextured faces can select a mip
    float2 uvDx = ddx(input.uv);
    float2 uvDy = ddy(input.uv);
    if (input.textured != 0)
    {
        return colorTexture.SampleGrad(input.uv, uvDx, uvDy);
    }
    float normalLengthSquared = dot(normal, normal);
    float diffuse = 0.0;
    if (normalLengthSquared > 0.0)
    {
        normal *= rsqrt(normalLengthSquared);
        const float3 lightDirection = normalize(float3(0.4, 0.8, 0.6));
        diffuse = max(dot(normal, lightDirection), 0.0);
    }

    return float4(input.color * (0.3 + 0.7 * diffuse), 1.0);
}

[shader("vertex")]
float4 wireframeVertMain([[vk::location(0)]] float3 position : POSITION) : SV_Position
{
    return worldToClip(mul(draw.world, float4(position, 1.0)));
}

[shader("fragment")]
float4 wireframeFragMain() : SV_Target0
{
    return float4(1.0, 1.0, 1.0, 1.0);
}
