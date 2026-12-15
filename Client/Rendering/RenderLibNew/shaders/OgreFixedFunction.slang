import AlphaTest;

public static const uint maxLights = 8;

public struct Light
{
	public float3 position;
	public float range;
	public float3 direction;
	public uint type;
	public float4 diffuse;
	public float4 specular;
	public float3 attenuation;
	public float falloff;
	public float2 spot;
};

public struct SceneBlock
{
	public float4x4 projection;
	public float4 ambient;
	public float2 pixelOffset;
	public uint lightCount;
	public Light lights[maxLights];
};

public struct ObjectBlock
{
	public float4x4 worldView;
	public float4 diffuse;
	public float4 ambient;
	public float4 specular;
	public float4 emissive;
	public float power;
	public float pointSize;
	public uint flags;
	public uint sources;
	public uint4 colorStage[2];
	public uint4 alphaStage[2];
	public uint4 coordStage[2];
	public float4 constant[2];
	public float4 textureFactor;
	public float4x4 textureMatrix[2];
	public Compare alphaFunction;
	public uint alphaReference;
};

public struct VertexOutput
{
	public float4 position : SV_Position;
	public float4 diffuse;
	public float4 specular;
	public float2 texCoord0;
	public float2 texCoord1;
#ifndef WGSL
	public float pointSize : SV_PointSize;
#endif
};
