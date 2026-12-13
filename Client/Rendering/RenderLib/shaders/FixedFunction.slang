import AlphaTest;

public static const uint maxLights = 8;

public struct Light
{
	public float4 position;
	public float4 diffuse;
	public float4 specular;
	public float4 spot;
	public float4 attenuation;
};

public struct SceneBlock
{
	public float4 ambient;
	public uint lightCount;
	public uint lighting;
	public float4x4 cameraRotation;
	public Light lights[maxLights];
};

public struct ObjectBlock
{
	public float4x4 modelViewProjection;
	public float4x4 modelView;
	public float4 color;
	public float4 normal;
	public float4 texCoord;
	public float3 specular;
	public float shininess;
	public Compare alphaFunction;
	public float alphaReference;
	public float2 viewport;
	public float lineWidth;
	public uint multisample;
};

public struct ImmediateVertex
{
	[[vk::location(0)]] public float4 position : POSITION;
	[[vk::location(1)]] public float3 normal : NORMAL;
	[[vk::location(2)]] public float4 color : COLOR;
	[[vk::location(3)]] public float2 uv : TEXCOORD0;
};

public struct VertexOutput
{
	public float4 position : SV_Position;
	public float4 color;
	public float3 specular;
	public float2 uv;
	public float3 reflection;
};

public struct FragmentInput
{
	public float4 color;
	public float3 specular;
	public float2 uv;
};

public struct Shading
{
	public float4 color;
	public float3 specular;
};

public Shading shade(SceneBlock scene, ObjectBlock object, float3 eye, float3 normal, float4 color)
{
	float3 view = normalize(-eye);
	float3 diffuse = scene.ambient.rgb;
	float3 specular = float3(0.0);
	uint lightCount = scene.lighting != 0 ? scene.lightCount : 0;

	for (uint i = 0; i < lightCount; i++)
	{
		Light light = scene.lights[i];
		float3 direction;
		float attenuation = 1.0;

		if (light.position.w == 0.0)
		{
			direction = normalize(light.position.xyz);
		}
		else
		{
			float3 delta = light.position.xyz / light.position.w - eye;
			float distance = length(delta);
			direction = delta / distance;
			attenuation = 1.0 / (light.attenuation.x + light.attenuation.y * distance + light.attenuation.z * distance * distance);
		}

		if (dot(-direction, light.spot.xyz) < light.spot.w)
		{
			attenuation = 0.0;
		}

		float incidence = dot(normal, direction);

		if (incidence > 0.0)
		{
			float highlight = max(dot(normal, normalize(direction + view)), 0.0);
			diffuse += attenuation * incidence * light.diffuse.rgb;
			specular += attenuation * (object.shininess > 0.0 ? pow(highlight, object.shininess) : 1.0) * light.specular.rgb;
		}
	}

	Shading result;
	result.color = saturate(float4(scene.lighting != 0 ? diffuse * color.rgb : color.rgb, color.a));
	result.specular = saturate(specular * object.specular);
	return result;
}

public VertexOutput transform(SceneBlock scene, ObjectBlock object, float4 position, float3 normal, float4 color, float2 uv)
{
	float3 eye = mul(object.modelView, position).xyz;
	float3 eyeNormal = normalize(mul((float3x3)object.modelView, normal));
	Shading shading = shade(scene, object, eye, eyeNormal, color);

	VertexOutput output;
	output.position = mul(object.modelViewProjection, position);
	output.color = shading.color;
	output.specular = shading.specular;
	output.uv = uv;
	output.reflection = mul((float3x3)scene.cameraRotation, reflect(-normalize(-eye), eyeNormal));
	return output;
}

public float4 modulate(ObjectBlock object, FragmentInput input, float4 texel)
{
	float4 color = input.color * texel;

	if (!alphaTest(object.alphaFunction, object.alphaReference, color.a))
	{
		discard;
	}

	color.rgb += input.specular;
	return color;
}
