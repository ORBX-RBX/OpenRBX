import AlphaTest;
import Celestial;
import FixedFunction;
import SeamedCube;

[[vk::binding(0, 0)]] ConstantBuffer<SkyBlock> sky;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;
[[vk::binding(0, 1)]] SamplerCube environment;

struct BoxOutput
{
	float4 position : SV_Position;
	float4 color;
	float3 direction;
};

[shader("vertex")]
BoxOutput vertexSkyBox(ImmediateVertex input)
{
	BoxOutput output;
	output.position = mul(object.modelViewProjection, input.position);
	output.color = saturate(input.color);
	output.direction = input.normal;
	return output;
}

struct BoxInput
{
	float4 color;
	float3 direction;
};

[shader("fragment")]
float4 fragmentSkyBox(BoxInput input) : SV_Target
{
	float4 color = input.color * sampleSeamed(environment, input.direction);

	if (!alphaTest(object.alphaFunction, object.alphaReference, color.a))
	{
		discard;
	}

	return color;
}

struct StarVertex
{
	[[vk::location(0)]] float4 star : TEXCOORD0;
};

struct StarOutput
{
	float4 position : SV_Position;
	float4 color;
	float3 disc;
};

static const float2 starCorner[6] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, -1), float2(1, 1), float2(-1, 1) };
static const float minPointSize = 1.0;
static const float maxPointSize = 189.875;

[shader("vertex")]
StarOutput vertexStar(StarVertex input, int vertexID : SV_VulkanVertexID)
{
	float4 star = input.star;
	float4 clip = mul(object.modelViewProjection, float4(star.xyz, 1.0));

	StarOutput output;
	output.position = float4(0.0, 0.0, -1.0, 1.0);
	output.color = float4(saturate(star.w * sky.brightness * sky.color.rgb), 1.0);
	output.disc = float3(0.0);

	if (clip.w > 0.0 && all(abs(clip.xy) <= clip.w))
	{
		float radius = clamp(star.w * sky.pointScale, minPointSize, maxPointSize) * 0.5 + 0.5;
		float2 offset = starCorner[vertexID] * radius;
		float2 center = (clip.xy / clip.w * 0.5 + 0.5) * object.viewport;

		output.position = float4((center + offset) / object.viewport * 2.0 - 1.0, clip.z / clip.w, 1.0);
		output.disc = float3(offset, radius);
	}

	return output;
}

struct StarInput
{
	float4 color;
	float3 disc;
};

[shader("fragment")]
float4 fragmentStar(StarInput input) : SV_Target
{
	float4 color = input.color;

	color.a *= saturate(input.disc.z - length(input.disc.xy));

	if (!alphaTest(object.alphaFunction, object.alphaReference, color.a))
	{
		discard;
	}

	return color;
}
