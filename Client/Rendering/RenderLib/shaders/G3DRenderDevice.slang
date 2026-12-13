import FixedFunction;
import SeamedCube;

[[vk::binding(0, 0)]] ConstantBuffer<SceneBlock> scene;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;
[[vk::binding(0, 1)]] Sampler2D base;
[[vk::binding(1, 1)]] SamplerCube environment;

[shader("vertex")]
VertexOutput vertexImmediate(ImmediateVertex input)
{
	return transform(scene, object, input.position, input.normal, input.color, input.uv);
}

struct LitVertex
{
	[[vk::location(0)]] float3 position : POSITION;
	[[vk::location(1)]] float3 normal : NORMAL;
	[[vk::location(2)]] float2 uv : TEXCOORD0;
};

[shader("vertex")]
VertexOutput vertexLit(LitVertex input)
{
	return transform(scene, object, float4(input.position, 1.0), input.normal, object.color, input.uv);
}

[shader("vertex")]
VertexOutput vertexVolume([[vk::location(0)]] float3 position : POSITION)
{
	return transform(scene, object, float4(position, 1.0), object.normal.xyz, object.color, object.texCoord.xy);
}

[shader("fragment")]
float4 fragmentModulate(FragmentInput input) : SV_Target
{
	return modulate(object, input, base.Sample(input.uv));
}

struct ReflectInput
{
	float4 color;
	float3 specular;
	float2 uv;
	float3 reflection;
};

[shader("fragment")]
float4 fragmentReflect(ReflectInput input) : SV_Target
{
	FragmentInput fragment;
	fragment.color = input.color;
	fragment.specular = input.specular;
	fragment.uv = input.uv;
	return modulate(object, fragment, base.Sample(input.uv) * sampleSeamed(environment, input.reflection));
}

struct LineVertex
{
	[[vk::location(0)]] float4 startPosition : POSITION0;
	[[vk::location(1)]] float3 startNormal : NORMAL0;
	[[vk::location(2)]] float4 startColor : COLOR0;
	[[vk::location(3)]] float2 startUV : TEXCOORD0;
	[[vk::location(4)]] float4 endPosition : POSITION1;
	[[vk::location(5)]] float3 endNormal : NORMAL1;
	[[vk::location(6)]] float4 endColor : COLOR1;
	[[vk::location(7)]] float2 endUV : TEXCOORD1;
};

struct LineOutput
{
	float4 position : SV_Position;
	float4 color;
	float3 specular;
	float2 uv;
	float4 coverage;
};

static const float2 lineCorner[6] = { float2(0, -1), float2(1, -1), float2(1, 1), float2(0, -1), float2(1, 1), float2(0, 1) };
static const float2 smoothLineWidthRange = float2(0.5, 10.0);
static const float2 aliasedLineWidthRange = float2(1.0, 10.0);

bool clipLine(inout float4 a, inout float4 b)
{
	float from[6] = { a.w - a.x, a.w + a.x, a.w - a.y, a.w + a.y, a.z, a.w - a.z };
	float to[6] = { b.w - b.x, b.w + b.x, b.w - b.y, b.w + b.y, b.z, b.w - b.z };
	float enter = 0.0;
	float leave = 1.0;

	for (int i = 0; i < 6; i++)
	{
		if (from[i] < 0.0 && to[i] < 0.0)
		{
			return false;
		}

		if (from[i] < 0.0)
		{
			enter = max(enter, from[i] / (from[i] - to[i]));
		}
		else if (to[i] < 0.0)
		{
			leave = min(leave, from[i] / (from[i] - to[i]));
		}
	}

	if (enter > leave)
	{
		return false;
	}

	float4 start = a;

	a = lerp(start, b, enter);
	b = lerp(start, b, leave);
	return true;
}

[shader("vertex")]
LineOutput vertexLine(LineVertex input, int vertexID : SV_VulkanVertexID)
{
	float2 corner = lineCorner[vertexID];
	bool last = corner.x != 0.0;
	VertexOutput start = transform(scene, object, input.startPosition, input.startNormal, input.startColor, input.startUV);
	VertexOutput end = transform(scene, object, input.endPosition, input.endNormal, input.endColor, input.endUV);
	VertexOutput endpoint = last ? end : start;
	float4 a = start.position;
	float4 b = end.position;

	LineOutput output;
	output.position = float4(0.0, 0.0, -1.0, 1.0);
	output.color = endpoint.color;
	output.specular = endpoint.specular;
	output.uv = endpoint.uv;
	output.coverage = float4(0.0);

	if (!clipLine(a, b))
	{
		return output;
	}

	float2 p0 = (a.xy / a.w * 0.5 + 0.5) * object.viewport;
	float2 p1 = (b.xy / b.w * 0.5 + 0.5) * object.viewport;
	float2 delta = p1 - p0;
	float extent = length(delta);

	if (extent == 0.0)
	{
		return output;
	}

	bool smooth = object.multisample == 0;
	float2 along = delta / extent;
	float2 across = float2(along.y, -along.x);
	float2 range = smooth ? smoothLineWidthRange : aliasedLineWidthRange;
	float width = clamp(object.lineWidth, range.x, range.y);
	float halfWidth = smooth ? width * 0.5 + 0.5 : width * 0.5;
	float halfLength = extent * 0.5 + 0.5;
	float cap = smooth ? 0.5 : 0.0;
	float4 clip = last ? b : a;
	float2 window = (last ? p1 + along * cap : p0 - along * cap) + across * (corner.y * halfWidth);

	output.position = float4((window / object.viewport * 2.0 - 1.0) * clip.w, clip.z, clip.w);
	output.coverage = float4(corner.y * halfWidth, halfWidth, last ? halfLength : -halfLength, halfLength);
	return output;
}

struct LineInput
{
	float4 color;
	float3 specular;
	float2 uv;
	float4 coverage;
};

[shader("fragment")]
float4 fragmentLine(LineInput input) : SV_Target
{
	FragmentInput fragment;
	fragment.color = input.color;
	fragment.specular = input.specular;
	fragment.uv = input.uv;

	if (object.multisample == 0)
	{
		float2 extent = input.coverage.yw;
		float2 covered = min(saturate(extent - abs(input.coverage.xz)), extent * 2.0 - 1.0);

		fragment.color.a *= covered.x * covered.y;
	}

	return modulate(object, fragment, base.Sample(input.uv));
}
