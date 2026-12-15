import AlphaTest;
import OgreFixedFunction;

static const uint lightingFlag = 1;
static const uint normalizeFlag = 2;
static const uint colorVertexFlag = 4;
static const uint specularFlag = 8;
static const uint diffuseFlag = 32;
static const uint specularColorFlag = 64;

static const uint lightSpot = 2;
static const uint lightDirectional = 3;

static const uint sourceColor1 = 1;
static const uint sourceColor2 = 2;

static const uint coordCameraNormal = 1;
static const uint coordCameraPosition = 2;
static const uint coordCameraReflection = 3;
static const uint coordSphereMap = 4;

static const uint coordIndexMask = 0xffff;
static const uint coordGenerationShift = 16;

static const uint transformDisable = 0;
static const uint transformProjected = 256;
static const uint transformCountMask = 0xff;

static const uint sourceShift = 2;
static const uint sourceMask = 3;

static const uint maxTextures = 2;

[[vk::binding(0, 0)]] ConstantBuffer<SceneBlock> scene;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;
[[vk::binding(0, 1)]] Sampler2D stage0;
#ifdef WGSL
[[vk::binding(2, 1)]] Sampler2D stage1;
#else
[[vk::binding(1, 1)]] Sampler2D stage1;
#endif

struct FixedFunctionVertex
{
	[[vk::location(0)]] float3 position;
	[[vk::location(1)]] float3 normal;
	[[vk::location(2)]] float4 diffuse;
	[[vk::location(3)]] float4 specular;
	[[vk::location(4)]] float4 texCoord0;
	[[vk::location(5)]] float4 texCoord1;
};

struct FragmentInput
{
	float4 diffuse;
	float4 specular;
	float2 texCoord0;
	float2 texCoord1;
};

float4 materialColor(uint source, float4 material, float4 diffuse, float4 specular)
{
	if (source == sourceColor1 && (object.flags & diffuseFlag) != 0)
	{
		return diffuse;
	}
	if (source == sourceColor2 && (object.flags & specularColorFlag) != 0)
	{
		return specular;
	}
	return material;
}

float3 transformNormal(float3 normal)
{
	float3 xAxis = object.worldView[0].xyz;
	float3 yAxis = object.worldView[1].xyz;
	float3 zAxis = object.worldView[2].xyz;
	float3x3 cofactor = float3x3(cross(yAxis, zAxis), cross(zAxis, xAxis), cross(xAxis, yAxis));
	float determinant = dot(xAxis, cross(yAxis, zAxis));
	return mul(cofactor, normal) / determinant;
}

float4 expand(float4 value, uint count)
{
	switch (count)
	{
	case 1:
		return float4(value.x, 1.0, 0.0, 0.0);
	case 2:
		return float4(value.xy, 1.0, 0.0);
	case 3:
		return float4(value.xyz, 1.0);
	default:
		return value;
	}
}

float2 textureCoordinate(uint stage, float4 texCoord0, float4 texCoord1, float3 eye, float3 normal)
{
	uint4 coord = object.coordStage[stage];
	uint index = coord.x & coordIndexMask;
	uint generation = coord.x >> coordGenerationShift;
	float4 input;

	switch (generation)
	{
	case coordCameraNormal:
		input = float4(normal, 1.0);
		break;
	case coordCameraPosition:
		input = float4(eye, 1.0);
		break;
	case coordCameraReflection:
	{
		float3 toEye = -normalize(eye);
		input = float4(2.0 * dot(toEye, normal) * normal - toEye, 1.0);
		break;
	}
	case coordSphereMap:
	{
		float3 toEye = -normalize(eye);
		float3 reflection = 2.0 * dot(toEye, normal) * normal - toEye;
		float denominator = 2.0 * sqrt(reflection.x * reflection.x + reflection.y * reflection.y + (reflection.z - 1.0) * (reflection.z - 1.0));
		input = float4(reflection.x / denominator + 0.5, reflection.y / denominator + 0.5, 1.0, 0.0);
		break;
	}
	default:
		input = expand(index == 0 ? texCoord0 : texCoord1, coord.w);
		break;
	}

	uint flags = coord.y;
	if (flags == transformDisable)
	{
		return input.xy;
	}

	float4 transformed = mul(input, object.textureMatrix[stage]);
	if ((flags & transformProjected) != 0)
	{
		uint count = flags & transformCountMask;
		float divisor = count == 4 ? transformed.w : count == 3 ? transformed.z : transformed.y;
		return transformed.xy / divisor;
	}
	return transformed.xy;
}

[shader("vertex")]
VertexOutput vertexFixedFunction(FixedFunctionVertex input)
{
	uint flags = object.flags;
	float4 position = float4(input.position, 1.0);
	float3 eye = mul(object.worldView, position).xyz;
	float3 normal = transformNormal(input.normal);
	if ((flags & normalizeFlag) != 0)
	{
		normal = normalize(normal);
	}

	float4 vertexDiffuse = input.diffuse.zyxw;
	float4 vertexSpecular = input.specular.zyxw;
	float4 diffuse;
	float4 specular;

	if ((flags & lightingFlag) != 0)
	{
		bool colorVertex = (flags & colorVertexFlag) != 0;
		uint sources = object.sources;
		float4 materialAmbient = colorVertex ? materialColor(sources & sourceMask, object.ambient, vertexDiffuse, vertexSpecular) : object.ambient;
		float4 materialDiffuse = colorVertex ? materialColor((sources >> sourceShift) & sourceMask, object.diffuse, vertexDiffuse, vertexSpecular) : object.diffuse;
		float4 materialSpecular = colorVertex ? materialColor((sources >> sourceShift * 2) & sourceMask, object.specular, vertexDiffuse, vertexSpecular) : object.specular;
		float4 materialEmissive = colorVertex ? materialColor((sources >> sourceShift * 3) & sourceMask, object.emissive, vertexDiffuse, vertexSpecular) : object.emissive;

		float3 diffuseSum = float3(0.0);
		float3 specularSum = float3(0.0);
		float3 toEye = -normalize(eye);

		for (uint i = 0; i < scene.lightCount; i++)
		{
			Light light = scene.lights[i];
			float3 toLight;
			float attenuation = 1.0;

			if (light.type == lightDirectional)
			{
				toLight = -normalize(light.direction);
			}
			else
			{
				float3 delta = light.position - eye;
				float distance = length(delta);
				if (distance > light.range)
				{
					continue;
				}
				toLight = delta / distance;
				attenuation = 1.0 / (light.attenuation.x + light.attenuation.y * distance + light.attenuation.z * distance * distance);

				if (light.type == lightSpot)
				{
					float rho = dot(-toLight, normalize(light.direction));
					if (rho <= light.spot.y)
					{
						attenuation = 0.0;
					}
					else if (rho <= light.spot.x)
					{
						attenuation *= pow((rho - light.spot.y) / (light.spot.x - light.spot.y), light.falloff);
					}
				}
			}

			float incidence = dot(normal, toLight);
			if (incidence > 0.0)
			{
				diffuseSum += light.diffuse.rgb * incidence * attenuation;
				if ((flags & specularFlag) != 0)
				{
					float highlight = dot(normal, normalize(toEye + toLight));
					if (highlight > 0.0)
					{
						specularSum += light.specular.rgb * pow(highlight, object.power) * attenuation;
					}
				}
			}
		}

		diffuse = float4(saturate(materialEmissive.rgb + materialAmbient.rgb * scene.ambient.rgb + materialDiffuse.rgb * diffuseSum), saturate(materialDiffuse.a));
		specular = float4(saturate(materialSpecular.rgb * specularSum), saturate(materialSpecular.a));
	}
	else
	{
		diffuse = vertexDiffuse;
		specular = vertexSpecular;
	}

	VertexOutput output;
	output.position = mul(scene.projection, float4(eye, 1.0));
	output.position.xy += scene.pixelOffset * output.position.w;
	output.diffuse = diffuse;
	output.specular = specular;
	output.texCoord0 = textureCoordinate(0, input.texCoord0, input.texCoord1, eye, normal);
	output.texCoord1 = textureCoordinate(1, input.texCoord0, input.texCoord1, eye, normal);
#ifndef WGSL
	output.pointSize = object.pointSize;
#endif
	return output;
}

static const uint opDisable = 1;
static const uint opSelectArg1 = 2;
static const uint opSelectArg2 = 3;
static const uint opModulate = 4;
static const uint opModulate2x = 5;
static const uint opModulate4x = 6;
static const uint opAdd = 7;
static const uint opAddSigned = 8;
static const uint opSubtract = 10;
static const uint opAddSmooth = 11;
static const uint opBlendDiffuseAlpha = 12;
static const uint opBlendTextureAlpha = 13;
static const uint opBlendFactorAlpha = 14;
static const uint opBlendCurrentAlpha = 16;
static const uint opDotProduct3 = 24;
static const uint opLerp = 26;

static const uint argDiffuse = 0;
static const uint argTexture = 2;
static const uint argSpecular = 4;
static const uint argConstant = 6;

struct StageInputs
{
	float4 diffuse;
	float4 current;
	float4 texel;
	float4 specular;
	float4 constant;
};

float4 argument(uint code, StageInputs inputs)
{
	float4 value;
	switch (code)
	{
	case argDiffuse:
		value = inputs.diffuse;
		break;
	case argTexture:
		value = inputs.texel;
		break;
	case argSpecular:
		value = inputs.specular;
		break;
	case argConstant:
		value = inputs.constant;
		break;
	default:
		value = inputs.current;
		break;
	}
	return value;
}

float4 operation(uint op, float4 arg1, float4 arg2, float4 arg0, StageInputs inputs)
{
	switch (op)
	{
	case opSelectArg1:
		return arg1;
	case opSelectArg2:
		return arg2;
	case opModulate:
		return arg1 * arg2;
	case opModulate2x:
		return arg1 * arg2 * 2.0;
	case opModulate4x:
		return arg1 * arg2 * 4.0;
	case opAdd:
		return arg1 + arg2;
	case opAddSigned:
		return arg1 + arg2 - 0.5;
	case opSubtract:
		return arg1 - arg2;
	case opAddSmooth:
		return arg1 + arg2 - arg1 * arg2;
	case opBlendDiffuseAlpha:
		return lerp(arg2, arg1, inputs.diffuse.a);
	case opBlendTextureAlpha:
		return lerp(arg2, arg1, inputs.texel.a);
	case opBlendFactorAlpha:
		return lerp(arg2, arg1, object.textureFactor.a);
	case opBlendCurrentAlpha:
		return lerp(arg2, arg1, inputs.current.a);
	case opDotProduct3:
		return float4(saturate(4.0 * dot(arg1.rgb - 0.5, arg2.rgb - 0.5)));
	case opLerp:
		return lerp(arg2, arg1, arg0);
	default:
		return inputs.current;
	}
}

[shader("fragment")]
float4 fragmentFixedFunction(FragmentInput input) : SV_Target
{
	float4 current = input.diffuse;

	for (uint stage = 0; stage < maxTextures; stage++)
	{
		uint4 color = object.colorStage[stage];
		if (color.x == opDisable)
		{
			break;
		}

		StageInputs inputs;
		inputs.diffuse = input.diffuse;
		inputs.current = current;
		inputs.specular = input.specular;
		inputs.constant = object.constant[stage];
		inputs.texel = float4(0.0, 0.0, 0.0, 1.0);
		if (object.coordStage[stage].z != 0)
		{
			inputs.texel = stage == 0 ? stage0.Sample(input.texCoord0) : stage1.Sample(input.texCoord1);
		}

		float4 rgb = operation(color.x, argument(color.y, inputs), argument(color.z, inputs), argument(color.w, inputs), inputs);
		uint4 alpha = object.alphaStage[stage];
		float alphaResult = alpha.x == opDisable ? current.a : operation(alpha.x, argument(alpha.y, inputs), argument(alpha.z, inputs), argument(alpha.w, inputs), inputs).a;
		current = saturate(float4(rgb.rgb, alphaResult));
	}

	if ((object.flags & specularFlag) != 0)
	{
		current.rgb = saturate(current.rgb + input.specular.rgb);
	}

	if (!alphaTest(object.alphaFunction, float(object.alphaReference) / 255.0, current.a))
	{
		discard;
	}
	return current;
}
