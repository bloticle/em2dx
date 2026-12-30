// EM2DX PBR + Paint/Thinner reactive surface shader (HLSL SM6.0)
struct PropSpot {
    float4 position, direction, attenuation;
    float4 shadow, local, color;
};
cbuffer FrameCB : register(b0) {
    float4x4 g_view_proj;
    float4 g_camera_pos;
    float4 g_sun_dir;     // xyz = dir toward light, w = intensity
    float4 g_sun_color;
    float g_time;
    uint features;
    float2 _pad0;
    float4 earRows[6];
    PropSpot spots[3];
};

struct SceneLight { float4 lightVector; float4 color; float4 attenuation; };

cbuffer DrawCB : register(b1) {
    float4x4 g_world;
    float g_toon_state;   // 0 = thinned, 1 = painted
    uint g_material_kind; // 0 = Opaque, 1 = ToonPaintable, 2 = ToonThinnable, 3 = Character
    float2 _pad1;
    float4 diffuse, ambient, emissive, specular;
    uint alphaFlags, alphaRef, vertexMode, lightCount;
    SceneLight lights[4];
    float4 sh[9];
    uint shaderFlags, emissionTextureId, rgbaTile, projectionSamplers;
};

Texture2D g_material_field : register(t6);
Texture2D g_emission : register(t5);
Texture2D g_projection_mask : register(t4);
Texture2D g_shadow : register(t3);
Texture2D g_albedo : register(t0);
Texture2D g_sourceColor : register(t11);
Texture2D g_normal : register(t1);
Texture2D g_orm    : register(t2); // R = AO, G = Roughness, B = Metallic
SamplerState g_samp : register(s0);
SamplerState g_clamp : register(s1);
SamplerState g_clampU : register(s2);
SamplerState g_clampV : register(s3);
SamplerState g_pointWrap : register(s4);
SamplerState g_pointClamp : register(s5);
SamplerState g_pointClampU : register(s6);
SamplerState g_pointClampV : register(s7);
SamplerState g_cutout : register(s8);
SamplerState g_paintMask : register(s9);
SamplerState g_paintDetail : register(s10);

struct VSIn {
    float4 color : COLOR0;
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float4 uv2 : TEXCOORD1;
    float4 corner : TEXCOORD2;
    float4 up : TEXCOORD3;
    float2 uv  : TEXCOORD0;
};

struct PSIn {
    float4 color : COLOR0;
    float4 pos       : SV_POSITION;
    float3 world_pos : TEXCOORD0;
    float3 world_nrm : TEXCOORD1;
    float2 uv        : TEXCOORD2;
    float2 uv2       : TEXCOORD3;
    float3 propTangent : TEXCOORD4;
    float3 propBitangent : TEXCOORD5;
    float3 propLight : TEXCOORD6;
    float3 propEye : TEXCOORD7;
    float3 propClip : TEXCOORD8;
    float4 propPoint : TEXCOORD9;
    float3 propSpot : TEXCOORD10;
};

void localLightWeights(inout PSIn o,float3 wp) {
    [unroll] for (uint i=0;i<3;++i) if (lightCount>i+1) {
        float3 d=spots[i].position.xyz-wp.xyz;
        float r=length(d);
        float cone=saturate((dot(-spots[i].direction.xyz,d/max(r,1e-8))-spots[i].position.w)*spots[i].direction.w);
        float fade=1-smoothstep(0,5,r-spots[i].attenuation.w);
        float power=spots[i].attenuation.x-r*spots[i].attenuation.y-r*r*spots[i].attenuation.z;
        o.propSpot[i]=saturate(power*fade)*cone*cone*(3-2*cone);
    }
    if (lightCount>=1) {
        float3 delta=float3(sh[0].w,sh[1].w,sh[2].w)-wp.xyz;
        float d=length(delta);
        float fade=1-smoothstep(0,5,d-sh[6].w);
        o.propPoint=float4(delta,saturate(fade*(sh[3].w-d*sh[4].w-d*d*sh[5].w)));
    }
}

PSIn VSMain(VSIn v) {
    PSIn o=(PSIn)0;
    if (shaderFlags==524288u) {
        o=(PSIn)0;
        o.pos=float4(v.pos.xy*float2(2,-2)+float2(-1,1)+sh[0].xy,0,1);
        o.uv=v.uv;
        return o;
    }
    float4 local = float4(v.pos,1);
    bool skinBasis=g_material_kind==7 && v.uv2.y==2;
    float3 skinT=v.color.xzw;
    bool depthWriter=shaderFlags==0x98400000u;
    if (depthWriter && sh[8].x>=2) {
        float2 phase=v.uv*float2(sh[3].x,-sh[3].y)+float2(sh[1].x,sh[0].x);
        phase=frac(phase*0.159154937+.5)*6.28318548-3.14159274;
        float2 weight=(float2(cos(phase.x),sin(phase.y))*.5+.5)*v.color.rg;
        local.xyz+=v.nrm*sh[2].x*(weight.y-weight.x);
    }
    if (((shaderFlags & 64) || (depthWriter && sh[8].x==1)) && v.color.g >= 0.48) {
        float left = v.color.g < 0.9 ? 1 : 0;
        float3 ear;
        [unroll] for (uint j=0;j<3;++j)
            ear[j]=dot(local,earRows[j]+left*earRows[j+3]);
        local.xyz=ear;
        // The palette is rigid. Rotate normals without the translation.
        float3 n=v.nrm;
        [unroll] for (uint k=0;k<3;++k) {
            float3 row=earRows[k].xyz+left*earRows[k+3].xyz;
            v.nrm[k]=dot(n,row);
            if (skinBasis) skinT[k]=dot(v.color.xzw,row);
        }
    }
    // PaintHose uses the original object-space basis for the environment
    // lookup. The particle variant expands the quad before world projection.
    if (shaderFlags & (32768u|8388608u)) {
        float3 n=v.nrm;
        if (shaderFlags & 67108864u) {
            float3 direction=normalize(v.pos-((shaderFlags&524288u)?sh[4].xyz:sh[8].xyz));
            float3 side=normalize(cross(direction,v.uv2.xyz)*v.corner.z);
            local.xyz+=side*v.corner.x*v.corner.y;
        } else if (shaderFlags & 65536u) {
            float4 a=v.uv2, b=v.corner;
            float3 up=lerp(normalize(v.up.xyz),earRows[5].xyz,sh[6].x);
            float3 facing=lerp(earRows[3].xyz,normalize(earRows[0].xyz-local.xyz*sh[6].y),earRows[4].x);
            float3 axis=normalize(cross(up,facing));
            float3 vertical=cross(facing,axis);
            float2 size=float2(a.w+a.z,a.w-a.z)*v.up.w;
            float3 delta=b.x*(axis*size.x*a.x+vertical*size.y*a.y)
                        +b.y*(vertical*size.x*a.y-axis*size.y*a.x);
            float2 pivot=float2(a.x*b.z,a.y*b.w)*v.up.w;
            local.xyz+=delta-axis*dot(pivot,a.wz)-vertical*(pivot.y*a.w-pivot.x*a.z);
            n=-lerp(facing,normalize(delta),v.nrm.x);
        }
        if (shaderFlags & 8388608u) {
            uint mode=shaderFlags>>28;
            if (mode==9 && sh[6].w>0) local.w=0;
            o.pos=mul(mul(local,g_world),g_view_proj);
            o.world_pos=o.pos.xyw;
            o.world_nrm=float3(0,0,dot(local,sh[7]));
            o.color=mode==0 && !(shaderFlags&524288u)?v.color*sh[2]:v.color;
            float3 uv=float3(v.uv,1);
            o.uv=float2(dot(uv,sh[0].xyz),dot(uv,sh[1].xyz));
            if (shaderFlags&524288u) {
                if ((shaderFlags&2097152u) && (mode==2 || mode==3)) {
                    float total=(v.color.b+v.color.r)+v.color.g;
                    float2 phase=total*sh[4].xy*(mode==2?sh[4].z:sh[4].y);
                    phase=frac(phase*.159154937+.5)*6.28318548-3.14159274;
                    float2 fade=max(0,sin(phase));
                    o.color.r=fade.x;
                    if (mode==2) o.color.g=fade.y;
                }
                if ((shaderFlags&2097152u)?mode==11:(mode==12 || mode==13))
                    o.world_pos.xy=float2(dot(uv,diffuse.xyz),dot(uv,ambient.xyz));
                if (sh[6].z!=0) o.color.a*=saturate((o.pos.z/o.pos.w-.93)*25);
                o.uv2=float2(dot(uv,sh[7].xyz),dot(uv,sh[8].xyz));
                return o;
            }
            o.uv2=mode==9?float2(dot(uv,sh[7].xyz),dot(uv,sh[8].xyz)):o.uv;
            if (shaderFlags & 4194304u) o.uv2=v.uv;
            if (mode==13) o.uv2=float2(dot(uv,diffuse.xyz),dot(uv,ambient.xyz));
            return o;
        }
        o.world_nrm=n;
        o.world_pos=float3(n.z,0,-n.x);
        o.color=v.color*float4(2,2,2,1);
        o.uv=v.uv;
        o.uv2=0;
        o.pos=mul(mul(local,g_world),g_view_proj);
        return o;
    }
    if ((shaderFlags&0x07ffffffu)==0x00400000u) {
        uint mode=shaderFlags>>27;
        o=(PSIn)0;
        o.pos=mul(mul(local,g_world),g_view_proj);
        o.color=v.color;
        o.uv=v.uv;
        if (mode==6 || mode==14 || mode==17 || mode==20 || mode==21) {
            float3 uv=float3(v.uv,1);
            o.uv=float2(dot(uv,earRows[0].xyz),dot(uv,earRows[1].xyz));
        }
        if (mode==21) o.world_nrm=v.nrm;
        if (mode==20) {
            float3 b=normalize(cross(v.color.xyz,v.nrm));
            o.world_nrm=v.nrm;
            o.world_pos=emissive.xyz-v.pos;
            o.color=float4(normalize(cross(b,v.nrm)),b.z);
            o.uv2=b.xy;
        }
        if (mode==17) {
            float3 q=float3(v.uv,1);
            o.uv2=float2(dot(q,earRows[2].xyz),dot(q,earRows[3].xyz));
            o.world_pos.xy=float2(dot(q,earRows[4].xyz),dot(q,earRows[5].xyz));
        }
        if (mode==18) {
            float4 n=float4(v.nrm,1);
            o.world_nrm=float3(dot(n,sh[1]),dot(n,sh[2]),dot(n,sh[3]));
            o.color.rgb*=2;
        }
        if (mode==16) o.uv+=earRows[0].xy;
        if (mode==0 || mode==14) o.color.rgb*=2;
        if ((mode>=1 && mode<=13) || mode==17) {
            float facing=dot(normalize(v.nrm),normalize(sh[6].xyz-v.pos));
            o.color.a-=pow(abs(1-facing),sh[7].y)*sh[7].z;
            o.color.rgb*=sh[7].x;
            if (mode!=1 && mode!=2 && mode!=6 && mode!=10 && mode!=17) o.color.a*=sh[7].x;
        }
        return o;
    }
    if ((shaderFlags & 0x18000000u)==0x18000000u) {
        float2 height=0;
        [unroll] for (int j=0;j<6;++j) {
            float angle=dot(local.xz,earRows[j].xy)+earRows[j].z;
            angle=frac(angle*.159154937+.5)*6.28318548-3.14159274;
            height[j/3]+=earRows[j].w*sin(angle);
        }
        local.xyz+=v.nrm*v.color.a*lerp(height.x,height.y,sh[8].x);
    }
    float4 wp = mul(local, g_world);
    if ((shaderFlags & ~4224u)==0x110000u) {
        o.pos=mul(_pad0.x?local:wp,g_view_proj);
        o.world_pos=wp.xyz;
        o.world_nrm=v.nrm;
        o.uv=v.uv;
        // The masked Glint VS doubles all of TEXCOORD5, including
        // the alpha used by both the color and shadow cutouts.
        o.color=v.color*float4(2,2,2,vertexMode==9?2:1);
        o.propClip=o.pos.xyw;
        o.propEye=diffuse.xyz-v.pos;
        o.propTangent=v.uv2.xyz;
        o.propBitangent=normalize(cross(v.uv2.xyz,v.nrm)*v.uv2.w);
        float3 n=normalize(float3(dot(v.nrm,lights[3].lightVector.xyz),
                                 dot(v.nrm,lights[3].color.xyz),dot(v.nrm,lights[3].attenuation.xyz)));
        float x=n.x,y=n.y,z=n.z;
        float3 irradiance=sh[0].xyz+.488602519*(y*sh[1].xyz+z*sh[2].xyz+x*sh[3].xyz)
            +1.09254849*(x*y*sh[4].xyz-y*z*sh[5].xyz-x*z*sh[7].xyz)
            +(.946174681*z*z-.31539157)*sh[6].xyz+.546274245*(x*x-y*y)*sh[8].xyz;
        o.propLight=2*saturate(irradiance/255);
        localLightWeights(o,wp.xyz);
        return o;
    }
    o.world_pos = wp.xyz;
    o.world_nrm = normalize(mul(float4(v.nrm, 0.0), g_world).xyz);
    o.uv = v.uv;
    o.color = v.color;
    if (shaderFlags==256u) o.color.rgb*=2;
    if (g_material_kind==7) {
        o.color=1;
        if (skinBasis) {
            // Skinning blends the normal and tangent independently. Restore
            // orthogonality after the ear palette and object transformation.
            float3 T=mul(float4(skinT,0),g_world).xyz;
            float3 B=cross(T,o.world_nrm);
            float b2=dot(B,B);
            if (b2>1e-8*dot(T,T) && abs(v.uv2.x)>.5) {
                B*=rsqrt(b2);
                o.propTangent=cross(o.world_nrm,B);
                o.propBitangent=B*sign(v.uv2.x);
            }
        }
    }
    if (shaderFlags & 131072u) o.color *= sh[5];
    if (_pad0.y && abs(v.corner.w)>.5 && dot(v.corner.xyz,v.corner.xyz)>.001) {
        // Gamebryo uses cross(T,N)*handedness. Interpolate both vertex
        // directions, including the authored splits on mirrored islands.
        float3 tangent=mul(float4(v.corner.xyz,0),g_world).xyz;
        float3 bitangent=cross(tangent,o.world_nrm);
        if (dot(bitangent,bitangent)>.00001) {
            bitangent=normalize(bitangent);
            o.propTangent=cross(o.world_nrm,bitangent);
            o.propBitangent=bitangent*sign(v.corner.w);
            // Layered static meshes reuse the prop-only interpolators.
            // v.up carries the UV rotation and relative handedness.
            if (_pad0.y>1.5 && abs(v.up.z)>.5) {
                if ((shaderFlags&12)==4 && sh[7].z==1) {
                    // DetailAlpha combines both maps in the primary tangent plane.
                    o.propLight=v.up.xyz;
                } else {
                    o.propLight=v.up.x*o.propTangent+v.up.y*o.propBitangent;
                    o.propEye=(v.up.x*o.propBitangent-v.up.y*o.propTangent)*v.up.z;
                }
            }
        }
    }
    if ((shaderFlags&4) && (sh[7].z==8 || sh[7].z==9) && sh[7].w==1) {
        o.propEye=sh[4].xyz-v.pos;
        localLightWeights(o,wp.xyz);
    }
    o.uv2 = v.uv2.xy;
    if (shaderFlags & 262144u) {
        uint variant=shaderFlags>>19;
        if (variant==4) o.color *= sh[6];
        if (variant==13) {
            // Object-space N, tangent, and signed binormal interpolate separately.
            o.world_nrm=v.nrm;
            o.world_pos=normalize(cross(v.color.xyz,v.nrm)*v.color.w);
        }
        if (variant==14) {
            float3 uv=float3(v.uv,1);
            o.uv=float2(dot(uv,sh[6].xyz),dot(uv,sh[7].xyz));
            o.uv2=o.uv+sh[8].xy;
        }
    }
    o.pos = mul(_pad0.x?local:wp, g_view_proj);
    // Mode 2 uses an unshifted full-size viewport. Match the prepass
    // before the perspective divide, including its float rounding.
    // Interior pigment samples the original clip position. Only rasterization
    // receives the half-pixel adjustment, including on projected cutaways.
    if ((shaderFlags&4) && (sh[7].z==5 || sh[7].z==6)) o.propClip=o.pos.xyw;
    if (_pad0.x==2) o.pos.xy+=float2(g_sun_dir.x,-g_sun_dir.y)*o.pos.w;
    return o;
}

float3 ACESFilm(float3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// Integrate single scattering along the camera ray up to the visible
// surface. Two drifting density waves are anchored in scene coordinates.
float3 atmosphere(float3 rgb,float3 world) {
    float3 ray=world-g_camera_pos.xyz;
    float distance=min(length(ray),3200);
    ray/=max(length(ray),0.001);
    float stepLength=distance/10;
    float transmittance=1;
    float3 scatter=0;
    [loop] for(int j=0;j<10;++j) {
        float3 pos=g_camera_pos.xyz+ray*((j+0.5)*stepLength);
        float cloud=.58+.22*sin(dot(pos,float3(.008,.002,.005))+g_time*.22)
                      +.2*sin(dot(pos,float3(-.003,.007,.002))-g_time*.14);
        float3 incident=float3(.35,.44,.62);
        float3 lamps=0;
        [loop] for(uint i=0;i<min(lightCount,4u);++i) {
            SceneLight light=lights[i];
            if (light.lightVector.w==3) {
                float phase=pow(saturate(dot(ray,normalize(light.lightVector.xyz))),6);
                incident+=saturate(light.color.rgb)*(.14+.68*phase);
            } else if ((features&2) && (light.lightVector.w==2 || light.lightVector.w==4)) {
                float3 delta=light.lightVector.xyz-pos;
                float d2=dot(delta,delta);
                float attenuation=max(1,dot(light.attenuation.xyz,float3(1,sqrt(d2),d2)));
                lamps+=saturate(light.color.rgb)/(attenuation*(1+d2*.00008));
            }
        }
        float fog=1-exp2(-cloud*stepLength*.00072);
        if (features&1) {
            scatter+=transmittance*incident*fog;
            transmittance*=1-fog;
        }
        if (features&2) scatter+=transmittance*lamps*cloud*stepLength*.0024;
    }
    return rgb*transmittance+scatter;
}

// The bloom target is an input to later passes. Never tone-map it here.
float4 emissiveLayer(PSIn p,uint variant) {
    float4 c=p.color, tint=sh[0];
    if (variant==2) return float4(tint.rgb*c.r*tint.a,1);
    float4 a=g_albedo.Sample(g_samp,p.uv);
    if (variant==0) return float4(a.rgb*(tint.rgb*c.r+sh[2].rgb*c.g),a.a*c.a*sh[1].x);
    if (variant==1 || variant==3 || variant==4 || variant==8)
        return float4(a.rgb*tint.rgb*c.r*(variant==8?1:tint.a),variant==4?a.a*c.a*sh[1].x:1);
    if (variant==5 || variant==6) {
        float2 mask=g_normal.Sample(g_samp,p.uv).rg;
        return float4(mask.r*tint.rgb*a.rgb,variant==6?lerp(1,a.a*c.a*sh[1].x,mask.g):1);
    }
    if (variant==7) return float4(a.rgb*lerp(tint.rgb*c.r*tint.a,sh[1].rgb,c.b),1);
    if (variant==9) {
        float mask=g_normal.Sample(g_samp,p.uv).g*c.a;
        return float4(mask*g_orm.Sample(g_samp,p.uv+tint.xy).rgb*a.rgb,1);
    }
    if (variant==10 || variant==11)
        return float4(a.r*tint.rgb*tint.a,variant==10?a.g*c.a*sh[1].x:1);
    if (variant==12) {
        float3 glow=g_normal.Sample(g_samp,p.uv*tint.x+sh[2].xy).rgb;
        return float4(glow*a.g*c.a*sh[1].rgb,1);
    }
    if (variant==13) {
        float3 n=a.xyz*2-1;
        float3 b=normalize(normalize(c.xyz)*n.x+normalize(p.world_pos)*n.y+normalize(p.world_nrm)*n.z);
        float3 eye=normalize(float3(dot(sh[0].xyz,b),dot(sh[1].xyz,b),dot(sh[2].xyz,b)));
        float2 uv=(float2(dot(sh[3].xyz,eye),dot(sh[4].xyz,eye))+1)*float2(.5,-.5);
        return float4((g_normal.Sample(g_samp,uv).rgb+sh[5].rgb)*g_orm.Sample(g_samp,p.uv).g,1);
    }
    if (variant==14) {
        float phase=g_normal.Sample(g_samp,p.uv2*tint.x).r;
        return float4(g_orm.Sample(g_samp,float2(0,phase)).rgb*a.g,1);
    }
    return float4(a.rgb,1);
}

// s0 in the retail pass is the changing paint render target. The bridge
// binds it separately from the two static material maps.
float4 paintSample(Texture2D tex, float2 uv, float2 state) {
    uint w,h;
    tex.GetDimensions(w,h);
    float2 size=float2(w,h);
    // Quantize before addressing so the adjacent triangles agree on exact
    // texel boundaries even when interpolation differs by a few ULPs.
    float2 st=round(uv*size*256)/256;
    if (state.x!=0) {
        float2 ij=state.y!=0?clamp(floor(st),0,size-1):floor(st)-size*floor(st/size);
        return tex.Load(int3(ij,0));
    }
    uv=st/size;
    return state.y!=0?tex.SampleLevel(g_clamp,uv,0):tex.SampleLevel(g_samp,uv,0);
}

float4 depthLayer(float depth,float alpha) {
    uint z=uint(round(saturate(depth)*16777215.0));
    return float4(float3(z>>16,(z>>8)&255,z&255)/255.,alpha);
}

float4 maskedParticle(PSIn p,uint mode) {
    if (mode==32 || mode==33) {
        float3 base=paintSample(g_albedo,p.uv,sh[5].xy).rgb;
        float4 gradient=paintSample(g_normal,saturate(p.color.rg),sh[5].zw);
        float threshold=paintSample(g_orm,p.uv2,specular.xy).a;
        float4 color=float4(base,1)*gradient*diffuse;
        if (mode==33) color*=ambient;
        return float4(saturate(color.rgb),p.color.b>=threshold?0:saturate(color.a));
    }
    if (mode==24 || mode==25) {
        float4 mark=paintSample(g_albedo,p.uv,sh[5].xy);
        float alpha=mark.a-diffuse.x;
        if (mode==24) return depthLayer(p.pos.z,max(0,alpha));
        return float4(mark.rgb*emissive.rgb+ambient.rgb,alpha);
    }
    if (mode==26) {
        float3 q=float3(p.uv,1);
        float2 a=float2(dot(q,diffuse.xyz),dot(q,ambient.xyz));
        float2 b=float2(dot(q,emissive.xyz),dot(q,specular.xyz));
        float2 offset=paintSample(g_normal,b,sh[5].zw).rg*sh[2].x;
        return paintSample(g_albedo,a+offset,sh[5].xy)*p.color;
    }
    if (mode==27) {
        float2 bend=paintSample(g_normal,p.uv2,sh[5].zw).ab-.5;
        float4 liquid=paintSample(g_albedo,p.uv+bend*sh[3].x,sh[5].xy);
        return liquid*paintSample(g_orm,p.world_pos.xy,specular.xy)*sh[2];
    }
    if (mode==28) {
        float2 bend=paintSample(g_normal,p.uv,sh[5].zw).rg-.5;
        float a=paintSample(g_albedo,p.uv2+bend*2*diffuse.x,sh[5].xy).a;
        return float4(specular.rgb,a*ambient.a*emissive.a);
    }
    if (mode==29) {
        float weight=paintSample(g_albedo,p.uv2,sh[5].xy).g*p.color.a;
        return float4(paintSample(g_normal,p.uv,sh[5].zw).rgb*weight,1);
    }
    if (mode==30) {
        float3 gradient=paintSample(g_normal,float2(p.color.r,0),sh[5].zw).rgb;
        return float4(gradient,p.color.r)*paintSample(g_albedo,p.uv,sh[5].xy).g;
    }
    if (mode==31) {
        float weight=paintSample(g_normal,p.uv,sh[5].zw).g*p.color.a;
        float3 emission=paintSample(g_orm,p.uv+diffuse.xy,specular.xy).rgb;
        float3 base=paintSample(g_albedo,p.uv,sh[5].xy).rgb;
        return float4(lerp(base,base*emission,weight),1);
    }
    if (mode==16 || mode==17) {
        float2 pair=paintSample(g_albedo,p.uv,sh[5].xy).rg;
        float2 q=float2(lerp(pair.x,pair.y,diffuse.x),diffuse.x);
        float4 palette=paintSample(g_normal,q,sh[5].zw);
        if (mode==17) palette*=ambient.x;
        return float4(palette.rgb,palette.a*p.color.a);
    }
    if (mode==21) {
        float2 bend=paintSample(g_normal,p.uv,sh[5].zw).rg;
        float4 base=paintSample(g_albedo,p.uv2+(bend-.5)*2*ambient.x,sh[5].xy);
        return base*p.color*float4(diffuse.rgb,1);
    }
    if (mode==22 || mode==23) {
        float3 q=float3(p.uv,1);
        float2 a=float2(dot(q,diffuse.xyz),dot(q,ambient.xyz));
        float2 b=float2(dot(q,emissive.xyz),dot(q,specular.xyz));
        float k=paintSample(g_albedo,a,sh[5].xy).r*paintSample(g_normal,b,sh[5].zw).r;
        if (mode==22) return float4(1,.995,.726,k*.65);
        return float4(sh[2].rgb+k*sh[4].rgb,k*sh[3].w);
    }
    if (mode>=18 && mode<=20) {
        float4 a=paintSample(g_albedo,p.uv,sh[5].xy);
        float4 b=paintSample(g_normal,p.uv2,sh[5].zw);
        if (mode==20) {
            float4 mask=(a+b-.5)*2;
            return float4(diffuse.rgb+mask.rgb*ambient.rgb,mask.a*diffuse.a);
        }
        float k=lerp(a.r,b.r,p.color.r);
        if (mode==18) return float4(diffuse.rgb+k*specular.rgb,k*(ambient.x+p.color.a*p.color.g*emissive.x));
        return float4(diffuse.rgb+k*ambient.rgb,k*p.color.a);
    }
    float2 uv=p.uv;
    if (mode==9) {
        float2 distortion=paintSample(g_albedo,uv,sh[5].xy).ra;
        float2 delta=abs(2*distortion-1);
        return float4(distortion,1,max(delta.x,delta.y)*sh[2].x);
    }
    if (mode==12) {
        float3 water=paintSample(g_normal,uv,sh[5].zw).rgb;
        float2 delta=water.rg-.5;
        float a=paintSample(g_albedo,p.uv2+sh[2].xy*delta,sh[5].xy).r;
        float b=paintSample(g_albedo,p.world_pos.xy+sh[3].xy*delta,sh[5].xy).g;
        return p.color*lerp(a,b,water.b);
    }
    float2 otherUV=(mode==1 || mode==7 || mode==8)?uv:p.uv2;
    float4 mask=paintSample(g_normal,otherUV,sh[5].zw);
    if (mode==13) {
        float2 bend=paintSample(g_orm,p.world_pos.xy,specular.xy).rg;
        uv+=2*((mask.rg-.5)*sh[2].xy+(bend-.5)*sh[3].xy);
    }
    if (mode==15) uv+=mask.rg*sh[2].x;
    if (mode==1) uv=p.uv2;
    if (mode==5) uv=(uv-.5)*sh[3].xy+sh[4].xy+.5;
    if (mode==6) uv+=(mask.rg-.5)*sh[2].xy;
    if (mode==7 || mode==8) uv=p.uv2+(mask.rg-.5)*2*sh[2].x;
    float4 texel=paintSample(g_albedo,uv,sh[5].xy);
    if (mode==10) return float4(mask.rgb,saturate(2*texel.g-1)*sh[2].x);
    if (mode==11) return float4(texel.rgb,mask.r<.5?1:0);
    if (mode==14) {
        float t=saturate((mask.r*p.color.r-p.color.g)/(p.color.b-p.color.g));
        return float4(texel.rgb,2*t*t*(3-2*t)*saturate(texel.a*p.color.a));
    }
    if (mode==15) return depthLayer(p.pos.z,texel.g*p.color.a);
    if (mode==6 || mode==13) return texel*p.color;
    if (mode==7) return float4(sh[4].rgb,texel.a*sh[3].a);
    if (mode==8) return texel*p.color*sh[3];
    if (mode==2) return float4(saturate(2*texel.rgb*saturate(sh[2].rgb*p.color.rgb)),
                               mask.r>sh[3].x?saturate(sh[4].x*p.color.a):0);
    if (mode==3 || mode==4) return float4(saturate(texel.rgb*sh[2].rgb),
        mask.r>=p.color.r?saturate(p.color.a*(mode==4?sh[2].a:1)):0);
    return float4(texel.rgb,mask.a)*p.color*sh[2];
}

float4 scrollingLayer(PSIn p,uint mode) {
    if (mode==19) return depthLayer(p.pos.z,1);
    if (mode==21) {
        float4 mark=paintSample(g_albedo,p.uv,earRows[2].xy);
        float t=saturate((mark.a*p.color.a-sh[5].x)*sh[7].x);
        // Retail supplies a fixed X bitangent and Z tangent for this pass.
        float3 bump=lerp(float3(0,0,1),2*mark.rgb-1,sh[6].x);
        float3 n=normalize(float3(bump.y,0,bump.x)+normalize(p.world_nrm)*bump.z);
        float3 world=normalize(float3(dot(n,sh[0].xyz),dot(n,sh[1].xyz),dot(n,sh[2].xyz)));
        float2 uv=(1+float2(dot(world,sh[3].xyz),dot(world,sh[4].xyz)))*float2(.5,-.5);
        float3 reflection=paintSample(g_normal,uv,earRows[3].xy).rgb;
        return float4(reflection*p.color.rgb,t*t*(3-2*t));
    }
    if (mode==20) {
        float3 bump=paintSample(g_normal,p.uv,earRows[3].xy).rgb*2-1;
        float3 n=normalize(bump.x*normalize(p.color.xyz)+bump.y*normalize(float3(p.uv2,p.color.a))
                           +bump.z*normalize(p.world_nrm));
        float3 world=normalize(float3(dot(n,sh[0].xyz),dot(n,sh[1].xyz),dot(n,sh[2].xyz)));
        float2 uv=(1+float2(dot(world,sh[3].xyz),dot(world,sh[4].xyz)))*float2(.5,-.5);
        float3 reflection=paintSample(g_orm,uv,earRows[4].xy).rgb;
        float4 mark=paintSample(g_albedo,p.uv,earRows[2].xy);
        float3 halfVector=normalize(normalize(p.world_pos)+sh[5].xyz);
        float shine=pow(clamp(dot(n,halfVector),.001,1),diffuse.x);
        float3 color=(reflection+mark.rgb)*ambient.rgb+sh[7].rgb+shine*sh[8].rgb;
        return float4(color,max(0,mark.a-sh[6].x));
    }
    if (mode==17) {
        float4 rays=paintSample(g_albedo,p.uv+sh[0].xy,sh[3].xy)
                   +paintSample(g_normal,p.uv2+sh[1].xy,sh[4].xy)
                   +paintSample(g_orm,p.world_pos.xy+sh[2].xy,sh[5].xy);
        return rays*float4(p.color.rgb,1)*p.color.a;
    }
    if (mode==18) {
        float2 q=normalize(p.world_nrm).xy*float2(.5,-.5)+.5;
        float4 env=paintSample(g_albedo,q,earRows[2].xy)*sh[0];
        return float4(saturate(env.rgb+p.color.rgb),env.a*p.color.a);
    }
    if (mode==15) return float4(p.color.rgb,1);
    float2 uv=p.uv;
    if (mode==0 || mode>=14) {
        float4 base=paintSample(g_albedo,uv,earRows[2].xy);
        if (mode==16) return base*p.color;
        return float4(base.rgb*(mode==0?max(sh[0].rgb,p.color.rgb):p.color.rgb),1);
    }
    if (mode==2) {
        float3 q=float3(uv,1);
        float2 a=float2(dot(q,sh[0].xyz),dot(q,sh[1].xyz))+sh[4].xy;
        float2 b=float2(dot(q,sh[2].xyz),dot(q,sh[3].xyz))+sh[5].xy;
        return .5*p.color*(paintSample(g_albedo,a,earRows[2].xy)+paintSample(g_normal,b,earRows[3].xy));
    }
    // The single-scroll hard cutoff places its offset after the threshold.
    float2 shift=mode==12?sh[1].xy:mode==13?sh[2].xy:sh[0].xy;
    float4 total=paintSample(g_albedo,uv+shift,earRows[2].xy);
    if (mode==1 || mode==6 || mode==10) {
        if (mode!=10) total+=paintSample(g_albedo,uv+sh[1].xy,earRows[2].xy);
        if (mode==6) total+=paintSample(g_albedo,uv+sh[2].xy,earRows[2].xy);
        return total*p.color.a/(mode==10?1:mode==1?2:3);
    }
    uint count=mode>=11?1:mode>=7?3:2;
    if (count>=2) total+=paintSample(g_normal,uv+sh[1].xy,earRows[3].xy);
    if (count==3) total+=paintSample(g_orm,uv+sh[2].xy,earRows[4].xy);
    total/=count;
    float opacity=total.a*p.color.a;
    if (mode==4 || mode==8 || mode==12)
        return depthLayer(p.pos.z,step(mode==12?sh[0].x:sh[count].x,opacity));
    bool soft=mode==3 || mode==7 || mode==11;
    uint minimum=mode==13?0:count+(soft?1:0);
    float threshold=sh[minimum+1].x;
    float ramp=saturate((opacity-threshold)*sh[count].x);
    return float4(total.rgb*max(sh[minimum].rgb,p.color.rgb),
                  soft?ramp*ramp*(3-2*ramp):step(threshold,opacity));
}

void testOpacity(float opacity) {
    if (alphaFlags & 512) {
        uint a = (uint)round(saturate(opacity)*255);
        uint f = (alphaFlags>>10)&7;
        bool accepted = f==0 || (f==1 && a<alphaRef) || (f==2 && a==alphaRef) ||
                    (f==3 && a<=alphaRef) || (f==4 && a>alphaRef) ||
                    (f==5 && a!=alphaRef) || (f==6 && a>=alphaRef);
        if (!accepted) discard;
    }
}

// World lighting. Work in linear radiance until the final film response.
// These emitters are shared across meshes, never taken from packed material rows.
struct Emitter { float4 source, energy, falloff, cone; uint4 identity; };
struct CrystalLight { float4 center, energy; };
struct FluidLight { float4 origin; float4 segment; float4 energy; };
cbuffer WorldLights : register(b2) {
    float4x4 worldClip, clipWorld;
    Emitter emitters[15]; // Key, seven local lights and their outgoing fades.
    float4 worldEye, indirect;
    float4x4 lightClip;
    float4 glassPlane[6]; // center.xyz, half width, normal.xyz, half height
    float4 fireRing, spareCaster;
    float lightIntensity[15];
    uint4 lightBins[64];
    CrystalLight crystals[256];
    uint4 crystalBins[256];
    uint4 fluidCounts;
    FluidLight fluids[192]; // electric, brush, carved sockets, other sources
    uint4 fluidBins[384];   // six independent 32-light pages, 64 bins each
    float4 sceneKey, sceneSky, sceneBounce, sceneHaze, scenePool, sceneAccent;
    float4 inkSites[272];
    float4 jumpDrops[92]; // two launches x 23 drops x two rows
    uint4 lightPages[1024];
};
float3 unitVector(float3 v) { return v*rsqrt(max(1e-9,dot(v,v))); }
float fifth(float t) { float x=t*t; return x*x*t; }

float spotPower(Emitter e,float3 rayFromLight) {
    float t=saturate((dot(e.cone.xyz,rayFromLight)-e.energy.w)*e.cone.w);
    float soft=t*t*(3-2*t);
    return e.source.w==4 ? pow(soft,e.falloff.w) : soft;
}

// Intersect the forward half of a cone with the visible ray. In the
// plane through the light and ray, (a,b) is the projected cone axis.
// Rotate to the two threshold directions, then project onto the ray.
// Distances are in units of the radial profile's characteristic length.
float2 beamInterval(float c,float a,float b,float r,float2 segment) {
    float h=sqrt(max(0,a*a+b*b-c*c));
    float2 roots=r*(a*c+float2(-1,1)*b*h)/max(1e-7,b*c+float2(1,-1)*a*h);
    if (a<=-c) roots.x=segment.x;
    if (a>= c) roots.y=segment.y;
    float2 t=clamp(roots,segment.xx,segment.yy);
    return t*rsqrt(1+t*t);
}

float beamIntegral(Emitter e,float3 ray,float3 off,float scale,float2 segment,float2 integral) {
    float a=dot(ray,e.cone.xyz);
    float q=max(1e-12,dot(off,off));
    float b=-dot(off,e.cone.xyz)*rsqrt(q);
    float r=sqrt(q)*scale;
    float c=e.energy.w;
    // Very wide cones can intersect the ray in two disjoint intervals.
    [branch] if (c<=0 || e.cone.w<=0) {
        float beam=0;
        [loop] for (int k=0;k<8;++k) {
            float u=lerp(integral.x,integral.y,(k+.5)/8.);
            float t=u*rsqrt(max(1e-8,1-u*u))/scale;
            beam+=spotPower(e,unitVector(ray*t-off));
        }
        return (integral.y-integral.x)*beam*.125;
    }
    [branch] if (a*a+max(0,b)*max(0,b)<=c*c) return 0;
    float2 outer=beamInterval(c,a,b,r,segment);
    [branch] if (outer.y<=outer.x) return 0;
    float innerCos=min(1,c+rcp(e.cone.w));
    float2 inner=beamInterval(innerCos,a,b,r,segment);
    // A grazing ray can miss the core. Split the penumbra where the
    // angular response peaks, including when that point is off screen.
    if (a*a+max(0,b)*max(0,b)<=innerCos*innerCos) {
        float peak=r*a/max(1e-7,b);
        inner=peak*rsqrt(1+peak*peak);
    }
    inner=clamp(inner,outer.xx,outer.yy);
    // The core integrates exactly. Use two Gaussian samples in each
    // penumbra, evenly weighted in integrated radial density.
    float2 span=float2(inner.x-outer.x,outer.y-inner.y);
    float4 u=float4(outer.xx,inner.yy)+span.xxyy*float4(.211324865,.788675135,.211324865,.788675135);
    float4 t=u*rsqrt(max(1e-8,1-u*u));
    float4 cosine=(a*t+b*r)*rsqrt(max(1e-12,t*t+r*r));
    float4 w=saturate((cosine-c)*e.cone.w);
    w=w*w*(3-2*w);
    [branch] if (e.source.w==4 && e.falloff.w!=1) w=pow(w,e.falloff.w);
    return inner.y-inner.x+.5*dot(span,w.xz+w.yw);
}

float3 radianceAt(Emitter e,float3 position,out float3 L) {
    bool distant=e.source.w==3;
    float3 delta=e.source.xyz-(distant?0:position);
    float d=max(.001,length(delta));
    L=delta/d;
    float attenuation=1;
    [branch] if (!distant) {
        float radius=max(.1,e.falloff.w);
        [branch] if (e.source.w>=5) {
            // Infer the emitter radius from its captured extent, then use a
            // finite inverse-square source with a smooth range window.
            float range=e.cone.w<0?radius*.60:max(radius+5,1.0);
            float r=d/range;
            float window=saturate(1-r*r*r*r);
            attenuation=window*window/(.38+3*r*r);
            if (e.source.w==6) attenuation*=spotPower(e,-L);
        } else {
            attenuation=rcp(max(.5,dot(e.falloff.xyz,float3(1,d,d*d))+.00004*d*d));
            [branch] if (e.source.w==4 && e.cone.w>0) attenuation*=spotPower(e,-L);
        }
    }
    return min(6,max(0,e.energy.rgb))*attenuation;
}

// The mask drives both visibility and shadow coverage. Keep old captures
// on the original anisotropic sampler when no live state was recorded.
void stencilOpacity(PSIn p) {
    float a=g_orm.Sample(g_cutout,p.uv).g*p.color.a;
    if ((alphaFlags&512) && ((alphaFlags>>10)&7)==6) clip(a-alphaRef/255.0);
    else testOpacity(a);
}

void projectedCutout(PSIn p) {
    // The projected stencil also clips the opaque paintable surface. The
    // independent D3D12 depth target does not contain the DX9 stencil bits.
    if (shaderFlags & 4096u) {
        float4 q=p.world_pos.x*earRows[0]+p.world_pos.y*earRows[1]+p.world_pos.z*earRows[2]+earRows[3];
        float a=g_projection_mask.Sample(g_paintMask,q.xy/q.w+0.5).a;
        float distance=1-a-earRows[4].x;
        float ramp=distance<0?0:saturate(distance*earRows[5].x);
        float keep=1-abs(((shaderFlags & ~4224u)==0x110000u?sh[8].w:sh[8].x)-(ramp>0.4 ? 1.0 : 0.0));
        clip(keep-0.5);
    }
}

float layerMix(PSIn p) {
    float factor=p.color.a;
    if (shaderFlags & 16) {
        float mask=g_orm.Sample(g_samp,(shaderFlags&32) ? p.uv2 : p.uv).g;
        // The emissive vein stores the first material in green. The
        // ordinary rock shader instead stores the second material there.
        float low=smoothstep(0,0.5,factor)*(sh[7].z==11?mask:1-mask);
        factor = (shaderFlags&32) ? 1-mask : lerp(low,1,smoothstep(0.5,1,factor));
    }
    return factor;
}
// Interpolation on a curved mesh can tip T into N again. Rebuild the
// frame once for both relief and lighting. Let a cancelling direction
// fade through zero instead of amplifying it to unit length at the seam.
void staticFrame(float3 N,inout float3 T,inout float3 B) {
    float3 axis=cross(T,N);
    axis*=rsqrt(max(1.0/9.0,dot(axis,axis)));
    T=cross(N,axis);
    B=axis*clamp(3*dot(axis,B),-1,1);
}
float3 layerNormal(float3 n,float3 N,float3 dx,float3 dy,float2 uv,PSIn p,bool modelBasis) {
    float2 u=ddx(uv),v=ddy(uv);
    float3 a=cross(dy,N),b=cross(N,dx);
    float3 T=unitVector(a*u.x+b*v.x),B=unitVector(a*u.y+b*v.y);
    float3 slope=(T*n.x+B*n.y)*sign(dot(dx,a));
    if (_pad0.y && !modelBasis) return N;
    if (modelBasis) slope=p.propTangent*n.x+p.propBitangent*n.y;
    // A valid steep normal still carries the strongest lateral detail.
    // Keep the length test for masks and fade only at the tangent plane.
    float valid=smoothstep(0,.10,n.z)*(1-smoothstep(.18,.42,abs(dot(n,n)-1)));
    return unitVector(N*max(.32,n.z)+1.48*valid*slope);
}
// Resolve pigment at the actual pixel position, without allocating a large
// texture per material. Work in UV space so the line stays on the model.
// Use only explicit LOD reads inside the footprint-dependent branch.
float4 closeColor(Texture2D source, float2 uv, float4 base, uint enabled, bool visible=true) {
    [branch] if (!(features & enabled)) return base;
    uint width,height;
    source.GetDimensions(width,height);
    float2 size=float2(width,height);
    float2 pos=uv*size-.5;
    float2 dx=ddx(pos), dy=ddy(pos);
    float span=sqrt(max(dot(dx,dx),dot(dy,dy)));
    [branch] if (!visible || span>=.90 || min(width,height)<16) return base;
    float2 f=frac(pos), origin=floor(pos)+.5;
    float4 u=float4(-1,0,1,2)-f.x, v=float4(-1,0,1,2)-f.y;
    float4 wx=1-.25*u*u, wy=1-.25*v*v;
    wx*=wx; wy*=wy;
    wx/=dot(wx,1); wy/=dot(wy,1);
    // Keep the kernel centered between texels. A small periodic drift
    // here turns into visible scallops on magnified, nearly axial curves.
    float2 bias=float2(dot(wx,u),dot(wy,v));
    wx*=1-u*bias.x/dot(wx,u*u);
    wy*=1-v*bias.y/dot(wy,v*v);
    wx/=dot(wx,1); wy/=dot(wy,1);
    const float3 luma=float3(.26,.62,.12);
    float3 mean=0, crossColor=0;
    float2 gradient=0;
    float m2=0, m3=0;
    // Center moments on a nearby color for precision on pale artwork.
    float ref=dot(base.rgb,luma);
    float2 inv=rcp(size);
    [unroll] for (int y=0;y<4;++y) {
        float4 row;
        [unroll] for (int x=0;x<4;++x) {
            float3 c=source.SampleLevel(g_pointWrap,(origin+float2(x-1,y-1))*inv,0).rgb;
            float w=wx[x]*wy[y], t=dot(c,luma)-ref;
            mean+=c*w;
            crossColor+=c*(t*w);
            row[x]=t;
        }
        float4 weighted=row*wx*wy[y];
        gradient+=float2(dot(u,weighted),v[y]*dot(weighted,1));
        m2+=dot(weighted,row);
        m3+=dot(weighted,row*row);
    }
    float mu=dot(mean,luma)-ref;
    float variance=max(.000001,m2-mu*mu);
    // In a two-color region, the third central moment divided by
    // variance is (1-2*coverage) times the separation of the pigments.
    float skew=(m3-mu*(3*m2-2*mu*mu))/variance;
    float gap=sqrt(skew*skew+4*variance);
    float coverage=.5-.5*skew/gap;
    float halfWidth=.069+.235*span;
    float target=smoothstep(.5-halfWidth,.5+halfWidth,coverage);
    float3 contour=mean+(target-coverage)*(gap/variance)*(crossColor-mean*mu);
    // A thin isolated stroke or repeating detail has little net direction.
    // Keep its local contrast instead of snapping it to a solid region.
    float coherent=smoothstep(.14,.38,dot(gradient,gradient)/variance);
    float edge=coherent*smoothstep(.0007,.005,variance);
    // A hard min/max clamp changes abruptly when the footprint crosses a
    // texel. Limit the contrast boost continuously in the direction of RGB.
    float3 linearColor=source.SampleLevel(g_samp,uv,0).rgb;
    float3 delta=linearColor-mean;
    float strength=rsqrt(1+1100*dot(delta,delta));
    float3 body=linearColor+delta*lerp(-.58,.85*strength,smoothstep(.00008,.0014,variance));
    float3 resolved=lerp(body,contour,edge);
    float mixAmount=1-smoothstep(.39,.90,span);
    return float4(lerp(base.rgb,saturate(resolved),mixAmount),base.a);
}

float4 surfaceAlbedo(PSIn p) {
    float4 base = g_albedo.Sample(g_samp, p.uv);
    if (shaderFlags & 8) {
        float4 second = g_normal.Sample(g_samp,p.uv2);
        base=lerp(second,base,layerMix(p));
    }
    return base;
}

// Separate character atlas. An oblique overhead light projects animated
// silhouettes onto floors even inside rooms where the sun is blocked.
float3 actorClip(float3 P) {
    // Snap after projecting. A vertical camera move must not shift
    // both axes of the shadow grid by a fractional texel.
    float2 slope=float2(.43,-.26);
    float2 origin=round((worldEye.xz-worldEye.y*slope)*32)/32;
    return float3((P.xz-P.y*slope-origin)/12,.5-(P.y-worldEye.y)/96);
}
// One texel is 1/64 of a game unit. This tile looks up at the actor,
// so the soles remain visible even when the torso overlaps the same ray.
float3 contactClip(float3 P) {
    float2 origin=round(worldEye.xz*64)/64;
    return float3((P.xz-origin)/6,.5+(P.y-worldEye.y)/96);
}
float4 ContactVS(VSIn v):SV_POSITION {
    PSIn p=VSMain(v);
    return float4(contactClip(p.world_pos),1);
}
PSIn ShadowVS(VSIn v) {
    PSIn p=VSMain(v);
    p.pos=g_material_kind==7 ? float4(actorClip(p.world_pos),1) : mul(float4(p.world_pos,1),lightClip);
    return p;
}
// Compile the exact color and shadow position expressions with no
// unused material interpolators. Cutouts keep the complete vertex output.
float4 CameraDepthVS(VSIn v) : SV_POSITION {
    return VSMain(v).pos;
}
float4 SolidShadowVS(VSIn v) : SV_POSITION {
    return ShadowVS(v).pos;
}
void ShadowPS(PSIn p) {
    projectedCutout(p);
    if (!(alphaFlags & 512)) return;
    float a=1;
    if ((shaderFlags & ~4224u)==0x110000u) {
        if (vertexMode==9) a=g_orm.Sample(g_samp,p.uv).g*p.color.a;
        else if (vertexMode==8) a=lights[1].color.w;
        else if (vertexMode==6) a=g_emission.Sample(g_samp,p.uv).g*p.color.a*lights[1].color.y;
        else if (vertexMode==3 || vertexMode==4) a=g_orm.Sample(g_samp,p.uv).g*p.color.a*lights[2].attenuation.x;
        else if (vertexMode==1) a=lights[0].attenuation.x;
    } else if ((shaderFlags&4) && sh[7].z==4) { stencilOpacity(p); return; }
    else a=surfaceAlbedo(p).a*(vertexMode==2?p.color.a:diffuse.a);
    testOpacity(a);
}

// Local visibility in World space. Rasterize the actual caster triangles on
// all three axes. A cell stores the union of eight half-cell samples, so a
// surface seen from two axes cannot accumulate twice. Align the volume to
// its coarsest level to keep all three grids stationary during camera pans.
RWTexture3D<uint> surfaceBits : register(u0);
RWTexture3D<float> fieldFine : register(u1);
RWTexture3D<float> fieldMid : register(u2);
RWTexture3D<float> fieldWide : register(u3);
RWTexture3D<uint> staticBits : register(u4);
Texture3D<float> blockers : register(t7);
RWTexture3D<float4> skyOutput : register(u5);
Texture3D<float4> skyCover : register(t12);
RWTexture3D<float4> radianceOutput : register(u6);
Texture3D<float4> roomRadiance : register(t13);
Texture2D veinMaskA : register(t8);
Texture2D veinMaskB : register(t9);
Texture2D veinColor : register(t10);
SamplerState fieldSampler : register(s11);

// Independently snap both cascades in world units. Never shift the fine
// lattice when crossing the larger grid's snap boundary.
float3 fieldUV(float3 P,uint cascade) {
    float inv=cascade==0?1./24.:1./48.;
    return P*inv-round(worldEye.xyz*(32*inv))*(1./32.)+.5;
}

PSIn FieldVS(VSIn v,uint instance:SV_InstanceID,out nointerpolation uint cascade:TEXCOORD11) {
    PSIn p=VSMain(v);
    cascade=instance>=3?1:0;
    uint axis=instance-3*cascade;
    float3 q=fieldUV(p.world_pos,cascade);
    q=axis==0?q:axis==1?q.yzx:q.zxy;
    p.pos=float4(q.xy*float2(2,-2)+float2(-1,1),q.z,1);
    return p;
}
void markSurface(float3 P,uint cascade,float2 uv) {
    int3 q=int3(floor(fieldUV(P,cascade)*256));
    if (all(q>=0) && all(q<256)) {
        uint sampleBit=(q.x&1)+2*(q.y&1)+4*(q.z&1);
        uint bits=1u<<sampleBit;
        // Three projections can hit the same wall. Unary channels turn
        // OR into componentwise max without another atomic or texture.
        if (cascade) {
            float3 pigment=g_albedo.SampleLevel(g_samp,uv,3).rgb;
            uint3 code=uint3(saturate(pigment)*7+.5);
            bits|=((1u<<code.x)-1u)<<8 | ((1u<<code.y)-1u)<<16 | ((1u<<code.z)-1u)<<24;
        }
        InterlockedOr(surfaceBits[(q>>1)+int3(128*cascade,0,0)],bits);
    }
}
struct SolidFieldIn {
    float4 pos : SV_POSITION;
    float3 world_pos : TEXCOORD0;
    float2 uv : TEXCOORD2;
};
SolidFieldIn FieldSolidVS(VSIn v,uint axis:SV_InstanceID,out nointerpolation uint cascade:TEXCOORD11) {
    PSIn p=FieldVS(v,axis,cascade);
    SolidFieldIn outVertex={p.pos,p.world_pos,p.uv};
    return outVertex;
}
// The field uses three projections per grid. Keep the vertex expression
// identical to instances 3..5 without depending on base-instance behavior.
SolidFieldIn FieldOuterVS(VSIn v,uint axis:SV_InstanceID,out nointerpolation uint cascade:TEXCOORD11) {
    return FieldSolidVS(v,axis+3,cascade);
}
void FieldSolidPS(SolidFieldIn p,nointerpolation uint cascade:TEXCOORD11) { markSurface(p.world_pos,cascade,p.uv); }
void FieldCutoutPS(PSIn p,nointerpolation uint cascade:TEXCOORD11) {
    ShadowPS(p);
    markSurface(p.world_pos,cascade,p.uv);
}

// One group reduces a 4x4x4 brick. Within each octant the low three
// index bits enumerate its 2x2x2 children. Filter occupied area, not
// volume: doubling cell width quadruples the area of a solid sheet.
groupshared float area[64];
[numthreads(4,4,4)]
void FilterFieldCS(uint3 brick:SV_GroupID,uint i:SV_GroupIndex) {
    uint3 octant=uint3(i>>3,i>>4,i>>5)&1u;
    uint3 sub=uint3(i,i>>1,i>>2)&1u;
    uint3 at=brick*4+octant*2+sub;
    // Occlusion is a union. Coincident dynamic and static samples count once.
    float a=saturate(countbits((surfaceBits[at] | staticBits[at])&255u)*.25);
    fieldFine[at]=a;
    area[i]=a;
    GroupMemoryBarrierWithGroupSync();
    if ((i&7)==0) {
        float sum=0;
        [unroll] for (uint j=0;j<8;j++) sum+=area[i+j];
        area[i]=saturate(sum*.25);
        fieldMid[at/2]=area[i];
    }
    GroupMemoryBarrierWithGroupSync();
    if (i==0) {
        float sum=0;
        [unroll] for (uint k=0;k<8;k++) sum+=area[k*8];
        fieldWide[brick]=saturate(sum*.25);
    }
}

// Project light through the physical opening along a shallow sky ray.
// The two coordinates are distances in the pane, independent of the eye.
float paneFootprint(float3 toPane,float3 axis,float2 extent,out float3 L) {
    float side=dot(toPane,axis);
    float3 sun=axis*sign(side)+float3(.23,.36,0)*float3(abs(axis.z),1,0)
        +float3(0,0,-.23*abs(axis.x));
    L=unitVector(sun);
    float3 q=toPane-abs(side)*sun;
    float2 border=extent-abs(float2(dot(q,cross(axis,float3(0,1,0))),q.y));
    float blur=.12+.055*abs(side);
    float2 trans=smoothstep(-blur,blur,border);
    return trans.x*trans.y*(1-smoothstep(9,16,abs(side)));
}

// Integrate overhead cover once per 1.5-unit room cell. The room mip
// contains projected area of the same triangles used for contact shadows.
// Follow five upward and four shallower paths so openings admit side light.
// We store coverage (zero outside the field), never the previous view's RGB.
[numthreads(4,4,4)]
void TraceSkyCS(uint3 cell:SV_DispatchThreadID) {
    static const int2 directions[9]={int2(0,0),int2(1,0),int2(-1,0),
        int2(0,1),int2(0,-1),int2(1,1),int2(-1,1),int2(1,-1),int2(-1,-1)};
    float blocked=0;
    [unroll] for (int d=0;d<9;++d) {
        float cover=0;
        [unroll] for (int i=1;i<=10;++i) {
            int2 stepXZ=directions[d]*(d<5?((i+1)>>1):i);
            int3 q=int3(cell)+int3(stepXZ.x,d<5?i:((i+1)>>1),stepXZ.y);
            // Reject the packed near grid on -X. Texture.Load returns zero
            // for out-of-range coordinates on the other five faces.
            float a=blockers.Load(int4(q+int3(32,0,0),2));
            float weight=1-smoothstep(7.,11.,float(i));
            cover=max(cover,q.x>=0?a*weight:0);
        }
        blocked+=cover*(d==0?.24:d<5?.12:.07);
    }
    // Store reflected light only on occupied cells. A separate dispatch
    // reads neighboring results, never a previous frame or the other view.
    float surface=blockers.Load(int4(cell+uint3(32,0,0),2));
    float3 outgoing=0;
    [branch] if (surface>0) {
        uint colors=0;
        [unroll] for (uint j=0;j<8;j++) {
            uint3 q=cell*4+uint3(128,0,0)+2*(uint3(j,j>>1,j>>2)&1);
            colors|=surfaceBits[q]|staticBits[q];
            colors|=surfaceBits[q+1]|staticBits[q+1];
        }
        float3 dye=colors==0?.32:float3(countbits(colors&0x7f00u),
            countbits(colors&0x7f0000u),countbits(colors&0x7f000000u))/7.;
        float3 P=(int3(cell)-15.5+round(worldEye.xyz/1.5))*1.5;
        float3 sun=emitters[0].energy.rgb;
        float3 incident=(.25+.85*sun)*(1-smoothstep(.23,.89,blocked));
        [loop] for(uint i=1;i<15;++i) {
            Emitter e=emitters[i];
            if (e.source.w==0) break;
            if (e.source.w==3) continue;
            float3 L;
            incident+=min(3,radianceAt(e,P,L))*lightIntensity[i]*.62;
        }
        // Match the per-surface slab lists. Long brush strokes never turn
        // into a scan of the complete light list for every voxel.
        uint3 bin=uint3(clamp((P-worldEye.xyz)*.5+32,0,63));
        [loop] for (uint page=0;page<fluidCounts.x;page+=32) {
            uint3 slab=bin+page*2;
            uint mask=fluidBins[slab.x].x & fluidBins[slab.y].y & fluidBins[slab.z].z;
            [loop] while(mask) {
                FluidLight f=fluids[page+firstbitlow(mask)];
                mask&=mask-1;
                float3 d=f.origin.xyz-P;
                d+=saturate(-dot(d,f.segment.xyz)*f.segment.w)*f.segment.xyz;
                float r2=dot(d,d),c2=f.energy.w*f.energy.w;
                float window=saturate(1-r2*f.origin.w);
                incident+=f.energy.rgb*(window*window*c2/(r2+c2));
            }
        }
        [loop] for (int k=0;k<6;k+=2) {
            float4 pane=glassPlane[k],axis=glassPlane[k+1];
            if (pane.w==0) break;
            float3 delta=pane.xyz-P,L;
            float beam=paneFootprint(delta,axis.xyz,float2(pane.w,axis.w),L);
            incident+=float3(1,.78,.47)*(beam*3.7+2/(1+dot(delta,delta)*.25));
        }
        outgoing=(.08+dye*dye)*incident;
    }
    radianceOutput[cell]=float4(saturate(outgoing*.25),blocked);
}

[numthreads(4,4,4)]
void GatherSkyCS(uint3 id:SV_DispatchThreadID) {
    static const int3 ray[10]={int3(1,0,0),int3(-1,0,0),int3(0,0,1),int3(0,0,-1),
        int3(1,0,1),int3(-1,0,1),int3(1,0,-1),int3(-1,0,-1),int3(0,-1,0),int3(0,1,0)};
    float4 local=roomRadiance.Load(int4(id,0));
    float3 reflected=0;
    float daylight=0;
    // Seek the first lit wall, floor or opening along each direction.
    // Surface area controls transmission past partial obstructions.
    [loop] for(int r=0;r<10;++r) {
        float visibility=1, opening=0;
        [unroll] for(int step=1;step<=5;++step) {
            int3 q=int3(id)+ray[r]*step;
            float4 sampleLight=roomRadiance.Load(int4(q,0));
            float amount=blockers.Load(int4(q+int3(32,0,0),2));
            float weight=visibility/(.8+.19*step*step);
            reflected+=sampleLight.rgb*(weight*amount);
            visibility*=1-amount;
            if(r<8 && all(q>=0) && all(q<32))
                opening=max(opening,(1-smoothstep(.16,.72,sampleLight.a))*weight*(1-amount));
        }
        daylight+=opening;
    }
    float shade=smoothstep(.23,.80,local.a);
    float3 irradiance=reflected*lerp(.18,.42,shade)+float3(.57,.78,1)*(.27*daylight*shade);
    skyOutput[id]=float4(saturate(irradiance),local.a);
}

// Use the smooth unperturbed receiver for the offset. Lighting detail
// must not move the ray origin into its own triangle.
// The two cascades occupy the left and right halves of each mip.
// Use the same physical cone diameters at distance. A room cell covers
// one near mip-1 cell. Move only the innermost tap off its own surface.
struct FieldLocation {
    float3 nearUV;
    float3 roomUV;
    float blend;
};
float fieldTap(float3 uv,float3 offset,float level,bool room) {
    float3 tap=uv+offset*(room?1./48.:1./24.);
    tap.x=(tap.x+(room?1:0))*.5;
    return blockers.SampleLevel(fieldSampler,tap,level);
}
float coverAt(float3 q,float3 N,bool room) {
    float first=fieldTap(q,N*(room?.48:.36),0,room);
    float mid=fieldTap(q,N*.68,room?0:1,room);
    float3 side=cross(N,float3(0,1,0))*.59;
    float3 center=N*1.23;
    float far=.5*(fieldTap(q,center+side,room?1:2,room)+fieldTap(q,center-side,room?1:2,room));
    return 1-(1-.88*first)*(1-.77*mid)*(1-.68*far);
}
float fieldCover(FieldLocation q,float3 N) {
    [branch] if (q.blend==0) return coverAt(q.nearUV,N,false);
    float outer=coverAt(q.roomUV,N,true);
    [branch] if (q.blend==1) return outer;
    return lerp(coverAt(q.nearUV,N,false),outer,q.blend);
}
float4 shadowTaps(float3 q,float3 ray,bool room) {
    float a=fieldTap(q,ray*(room?.56:.38),0,room);
    float b=fieldTap(q,ray*.68,room?0:1,room);
    float c=fieldTap(q,ray*1.12,room?0:1,room);
    float d=fieldTap(q,ray*1.78,room?1:2,room);
    return float4(a,b,c,d);
}
float fieldShadow(FieldLocation q,float3 N,float3 L,float reach) {
    float facing=dot(N,L);
    float3 ray=L+N*max(0,.74-facing);
    // Resolve the near-only case before fetching the room cascade. Only
    // the overlap needs both footprints live for interpolation.
    float4 taps;
    [branch] if(q.blend==0) taps=shadowTaps(q.nearUV,ray,false);
    else {
        float4 outer=shadowTaps(q.roomUV,ray,true);
        [branch] if(q.blend==1) taps=outer;
        else taps=lerp(shadowTaps(q.nearUV,ray,false),outer,q.blend);
    }
    float4 w=taps*smoothstep(float4(.31+.16*q.blend,.54,.92,1.40),float4(.49+.16*q.blend,.85,1.38,2.28),reach);
    return smoothstep(.02,.28,facing)*(1-(1-.88*w.x)*(1-.83*w.y)*(1-.75*w.z)*(1-.64*w.w));
}

// GatherRed returns the lower row left-to-right, then the upper row
// right-to-left. Swizzle into row-major order for a separable tent.
float4 shadowBlock(int2 at) {
    return g_shadow.GatherRed(g_clamp,(float2(at)+1)/float2(2304,1536)).wzxy;
}
float4 tentWeights(int2 offset,float2 f) {
    float2 a=2-abs(float2(offset)-f), b=2-abs(float2(offset+1)-f);
    return float4(a.x,b.x,a.x,b.x)*float4(a.yy,b.yy);
}

float sunVisibility(float3 position,float3 N) {
    float3 L=unitVector(emitters[0].source.xyz);
    float3 q=mul(float4(position+N*.032,1),lightClip).xyz;
    float edge=max(abs(q.x),abs(q.y));
    if (edge>=.995 || q.z<=0 || q.z>=1) return 1;
    uint w=1536,h=1536;
    float2 texel=(.5+q.xy*float2(.5,-.5))*float2(w,h)-.5;
    float2 f=frac(texel);
    int2 at=int2(floor(texel));
    float z=q.z-(.012+.035*(1-saturate(dot(N,L))))/320;
    // Continuous tent kernel. Fractional weights avoid jumps at texel edges.
    float lit=0;
    [unroll] for (int y=-1;y<=1;y+=2)
    [unroll] for (int x=-1;x<=1;x+=2) {
        int2 off=int2(x,y);
        // A roof remains a blocker beyond the old short contact range.
        lit+=dot(tentWeights(off,f),step(z,shadowBlock(at+off)));
    }
    return lerp(lit/16,1,smoothstep(.78,.995,edge));
}

float contactOcclusion(float3 P,float3 N) {
    float3 q=contactClip(P);
    float edge=max(abs(q.x),abs(q.y));
    [branch] if (edge>=.99 || q.z<=0 || q.z>=1 || N.y<=0) return 0;
    float2 uv=(q.xy*float2(.5,-.5)+.5)*768-.5;
    float2 f=frac(uv);
    int2 at=int2(floor(uv))+int2(1536,768);
    // Test separation before filtering. Blending raw depths would interpolate
    // between a foot and the empty clear value at every silhouette.
    float4 gap=(shadowBlock(at)-q.z)*96;
    float4 coverage=smoothstep(-.05,-.012,gap)*(1-smoothstep(.018,.16,gap));
    float shade=lerp(lerp(coverage.x,coverage.y,f.x),lerp(coverage.z,coverage.w,f.x),f.y);
    return shade*smoothstep(0,.6,N.y)*(1-smoothstep(.78,.99,edge));
}

float actorVisibility(float3 P,float3 N) {
    float3 q=actorClip(P);
    if (max(abs(q.x),abs(q.y))>.99 || q.z<=0 || q.z>=1) return 1;
    float2 uv=(q.xy*float2(.5,-.5)+.5)*768-.5;
    int2 at=int2(floor(uv))+int2(1536,0);
    float2 f=frac(uv);
    // An empty footprint contributes exactly zero. Still apply contact
    // occlusion below, and keep the same 16 taps and order for blockers.
    float4 d0=shadowBlock(at+int2(-1,-1));
    float4 d1=shadowBlock(at+int2(1,-1));
    float4 d2=shadowBlock(at+int2(-1,1));
    float4 d3=shadowBlock(at+int2(1,1));
    float occlusion=0;
    [branch] if(any(min(min(d0,d1),min(d2,d3))<q.z)) {
        {
            float4 d=(q.z-d0)*96;
            occlusion+=dot(tentWeights(int2(-1,-1),f),smoothstep(.004,.04,d)*(1-smoothstep(1.8,4,d)));
        }
        {
            float4 d=(q.z-d1)*96;
            occlusion+=dot(tentWeights(int2(1,-1),f),smoothstep(.004,.04,d)*(1-smoothstep(1.8,4,d)));
        }
        {
            float4 d=(q.z-d2)*96;
            occlusion+=dot(tentWeights(int2(-1,1),f),smoothstep(.004,.04,d)*(1-smoothstep(1.8,4,d)));
        }
        {
            float4 d=(q.z-d3)*96;
            occlusion+=dot(tentWeights(int2(1,1),f),smoothstep(.004,.04,d)*(1-smoothstep(1.8,4,d)));
        }
    }
    float projected=.76*occlusion/16*saturate(dot(N,float3(.43,1,-.26))*2);
    // Limit combined attenuation where the key already casts a dark shadow.
    return (1-projected)*(1-.66*contactOcclusion(P,N));
}

// The oblique actor tile also records the nearest limb along the overhead
// light ray. Correct each tap for the receiver plane before testing depth.
// Using the interpolated model normal keeps normal-map detail out of the bias.
float actorSelfVisibility(float3 P,float3 normal) {
    float3 q=actorClip(P);
    float facing=dot(normal,float3(.43,1,-.26));
    float edge=max(abs(q.x),abs(q.y));
    [branch] if (edge>=.99 || q.z<=0 || q.z>=1 || facing<=.08) return 1;
    float2 uv=(q.xy*float2(.5,-.5)+.5)*768-.5;
    int2 at=int2(floor(uv))+int2(1536,0);
    float2 f=frac(uv);
    // A texel spans 1/32 world unit in the projected X,-Z plane.
    float2 slope=normal.xz*float2(-1,1)/(32*max(facing,.20));
    float bias=.014+.018*(1-saturate(facing));
    float sum=0;
    [unroll] for (int y=-1;y<=1;y+=2)
    [unroll] for (int x=-1;x<=1;x+=2) {
        int2 off=int2(x,y);
        float4 delta=(q.z-shadowBlock(at+off))*96;
        delta-=dot(float2(off)-f,slope)+float4(0,slope.x,slope.y,slope.x+slope.y);
        float4 cover=smoothstep(bias,bias+.09,delta)*(1-smoothstep(1.8,4,delta));
        sum+=dot(tentWeights(off,f),cover);
    }
    return 1-sum*(1.0/16)*smoothstep(.08,.52,facing)*(1-smoothstep(.90,.99,edge));
}

// World-space lighting for the machine chamber. A ribbon of falling paint
// lights the carved heads. A narrower reflected band reaches the machine.
// Evaluate the spectrum along the physical row of splash origins, in the
// same red-to-violet order as the five animated pool meshes.
float3 fallsSpectrum(float x) {
    float4 t=smoothstep(float4(0,1,2,3),float4(1,2,3,4),x);
    float3 c=lerp(float3(1,.058,.019),float3(1,.48,.025),t.x);
    c=lerp(c,float3(.062,1,.42),t.y);
    c=lerp(c,float3(.026,.46,1),t.z);
    return lerp(c,float3(.85,.046,1),t.w);
}

// Small solids in the depth-tested World pass. Each instance builds an
// octahedral shell with smooth ellipsoid normals. No sprite atlas, dynamic
// vertex upload, or history is needed to recover a particle after a pan.
struct DropIn {
    float4 pos:SV_Position;
    float3 axis:TEXCOORD0;
    float3 eye:TEXCOORD1;
    float4 pigment:COLOR0;
};
float3 dropSeed(float3 p) {
    p=frac(p*float3(.1031,.1030,.0973));
    p+=dot(p,p.yzx+33.33);
    return frac((p.xxy+p.yxx)*p.zyx);
}
// Keep the material frame in the same palette and object space as VSMain.
float3 inkDirection(float3 v,uint site) {
    if (site<10) {
        float3 rotated;
        [unroll] for (uint i=0;i<3;i++)
            rotated[i]=dot(v,earRows[i].xyz+(site>=5?earRows[3+i].xyz:0));
        v=rotated;
    }
    return unitVector(mul(float4(v,0),g_world).xyz);
}
// The line of the neck is a cubic. Two time samples drive the bend
// instead of turning every old animation pose into a corner in the ink.
float3 inkDrag(float3 delta,float limit) {
    delta.y=0;
    return delta*(limit*rsqrt(.0225+dot(delta,delta)));
}
float3 threadCenter(float t,float3 N,float3 nearDrag,float3 farDrag,float height,float size) {
    float s=1-t;
    float3 up=float3(0,1,0);
    float3 shoulder=N*(.017*size);
    float3 bend=nearDrag+up*(height*.42);
    return shoulder*(3*s*s*t)+bend*(3*s*t*t)+(farDrag+up*height)*(t*t*t);
}
PSIn inkSplash(uint vid,uint i) {
    PSIn o=(PSIn)0;
    float4 drop=jumpDrops[2*i],motion=jumpDrops[2*i+1];
    float3 axis=unitVector(motion.xyz);
    float3 right=unitVector(cross(axis,abs(axis.x)<.85?float3(1,0,0):float3(0,0,1)));
    uint c=vid%6;
    float phi=((vid/6+uint(c==1 || c==3 || c==5))%12)*.523598776;
    float theta=(vid/72+uint(c==2 || c==4 || c==5))*.196349541;
    float3 radial=right*cos(phi)+cross(axis,right)*sin(phi);
    float z=-cos(theta),r=sin(theta),taper=.85+.15*z;
    float3 pos=radial*(r*taper)+axis*z*motion.w;
    o.world_pos=drop.xyz+pos*drop.w*(1.-smoothstep(7.,14.,length(worldEye.xyz-drop.xyz)));
    o.world_nrm=unitVector(radial*(r*motion.w)+axis*(z*taper-.15*r*r));
    o.pos=mul(float4(o.world_pos,1),worldClip);
    o.color=1;
    o.propClip.y=1;
    o.uv=float2(inkSites[0].w,inkSites[1].w);
    return o;
}
PSIn WorldInkVS(uint vid:SV_VertexID,uint j:SV_InstanceID) {
    if (j>=16) return inkSplash(vid,j-16);
    PSIn o=(PSIn)0;
    uint base=17*j;
    float clock=inkSites[2].w;
    float seed=frac(j*.618034+.123);
    float age=frac(clock*.4+seed)*2.5;
    float end=(j==1 || j==4 || j==6 || j==8 || j==9 || j==11 || j==13)?1.0:1.25;
    // A common clock keeps all 16 sites in phase through pickups and use.
    // Paint shortens the visible cycle. Thinner holds more threads at once.
    float guardians=clamp(inkSites[10].w,-3.,3.);
    end+=.16*guardians;
    float release=saturate((age-end)*4.5);
    float motion=saturate(length(inkSites[base].xyz-inkSites[base+6].xyz)*5);
    float weight=smoothstep(0,.16,age)*(1-smoothstep(end+.05,end+.23,age));
    float growth=smoothstep(.04,.46,age);
    float scale=(.41+.48*frac(seed*4.1)+.16*motion)*(1.+.138*guardians);
    float size=weight*(.85+.15*frac(seed*15));
    float height=scale*growth*(.052+.044*smoothstep(.18,1.45,age));
    uint c=vid%6;
    uint node=vid/72+uint(c==2 || c==4 || c==5);
    float a=((vid/6+uint(c==1 || c==3 || c==5))%12)*.523598776;
    float t=min(node*.1,1.);
    float bead=-cos(max(0.,float(node)-10.)*.523598776);
    // Start with a flared skirt embedded in the animated surface. Let
    // the neck turn upward only after clearing the local tangent plane.
    float3 N=inkDirection(float3(inkSites[base+3].w,inkSites[base+4].w,inkSites[base+5].w),j);
    float3 T=inkDirection(float3(inkSites[base+6].w,inkSites[base+7].w,inkSites[base+8].w),j);
    float hand=inkSites[base+9].w;
    float3 up=float3(0,1,0);
    if (dot(N,N)<.5) N=up;
    float3 root=inkSites[base].xyz;
    float sway=base+clock*2.513274;
    float3 curl=float3(sin(sway),0,cos(sway+seed))*.13*height;
    float3 nearDrag=inkDrag(inkSites[base+4].xyz-root,.29*height)-curl;
    float3 farDrag=inkDrag(inkSites[base+11].xyz-root,.61*height)+curl;
    float3 p=root+threadCenter(t,N,nearDrag,farDrag,height,size);
    // The buried ring and the first visible ring are normal to the skin.
    // A contracting foot stays on the source mesh as the bead lifts.
    if (node==0) p=root-N*.012*size;
    float3 A=threadCenter(max(0.,t-.1),N,nearDrag,farDrag,height,size);
    float3 B=threadCenter(min(1.,t+.1),N,nearDrag,farDrag,height,size);
    float3 axis=unitVector(lerp(N*.01,B-A,smoothstep(.05,.3,t))+up*.00005);
    float beadRadius=.012*size*(1.+.09*guardians);
    // All cap rings share the terminal tangent. Their length depends on
    // drop size, independent of the velocity of the arm or the camera.
    float pinch=smoothstep(0,.42,release);
    // The widest section lies on ring 13. When attached, everything
    // below it is one tapered body. Only the top hemisphere is round.
    float lift=release*release*.118;
    p+=axis*((1.+bead)*beadRadius)+up*(lift*smoothstep(.4,1.,t));
    // Rotate a common cross section into the strand, avoiding a changing
    // reference axis when fast sideways motion passes the camera.
    float3 x=float3(1,0,0)-axis.x*(axis+up)/max(.001,1+axis.y);
    if (axis.y<-.98) x=unitVector(cross(axis,float3(0,0,1)));
    float3 radial=x*cos(a)+cross(axis,x)*sin(a);
    // Match both radius and slope at the waist and crown. A sphere
    // intersecting a cylinder leaves a ledge and a split highlight.
    float width=size*(1.+.09*guardians);
    float lengthToCrown=max(.001,height+beadRadius);
    float along=saturate((height*t+beadRadius*(1.+bead))/lengthToCrown);
    float shoulder=saturate((along-.32)/.68);
    float foot=1.-smoothstep(.02,.42,along);
    float radius=width*lerp(.0042,.012,shoulder*shoulder*(3.-2.*shoulder))+.011*size*foot;
    float slope=.0078*width*6.*shoulder*(1.-shoulder)/(.68*lengthToCrown);
    float circle=sqrt(saturate(1.-bead*bead));
    // The underside rolls up only as the tether pinches shut. Keep
    // the two sides of ring 10 coincident through the entire release.
    float detached=node>=13 ? 1. : pinch;
    if (node>=10) radius=lerp(radius,beadRadius*circle,detached);
    else radius*=1.-smoothstep(.37*(1.-t),.37*(1.-t)+.42,release);
    radius*=1-smoothstep(7,14,length(worldEye.xyz-p));
    float3 side=unitVector(radial+axis*(.67*foot-slope));
    if (node>=10) side=unitVector(lerp(side,radial*circle+axis*bead,detached));
    float blend=1-smoothstep(.10,.36,t);
    // The outer edge of the foot turns with the curved ear or forearm.
    // A flat normal across the whole ring gives a hard specular patch.
    float3 skin=unitVector(N+radial*radius*(j<10?15:27));
    float3 eye=unitVector(worldEye.xyz-root);
    o.world_nrm=unitVector(lerp(side,skin,blend));
    if (j<10) {
        // A rim normal can point behind the visible face, laying a broad
        // grazing reflection across the foot. Round the contact into the
        // visible hemisphere by distance, including newly forming tips.
        float contact=1.-smoothstep(.012,.036,length(p-root));
        float facing=dot(o.world_nrm,eye);
        o.world_nrm=unitVector(o.world_nrm+eye*(contact*max(0.,.65-facing)));
    }
    float3 bitangent=cross(T,o.world_nrm);
    if (j>=10 && abs(hand)>.5 && dot(bitangent,bitangent)>1e-7) {
        bitangent=unitVector(bitangent);
        o.propTangent=cross(o.world_nrm,bitangent);
        o.propBitangent=bitangent*sign(hand)*blend;
    }
    o.world_pos=p+radial*radius;
    o.pos=mul(float4(o.world_pos,1),worldClip);
    o.color=1;
    // A thin contact band lets the actual skin win at the intersection.
    // Only the strand pipeline enables blending. Preserve full coverage
    // once the neck has separated from the surface.
    float front=smoothstep(.62,.90,dot(N,eye));
    o.propClip.x=front*(1-smoothstep(.078,.218,t));
    if (j<10) {
        // Feather the portion projected inside the curved ear, leaving
        // the actual silhouette opaque. A contact ring straddles both.
        float3 delta=o.world_pos-root;
        float3 plane=delta-eye*dot(delta,eye);
        float inset=-dot(plane,N)-5.*dot(plane,plane);
        o.propClip.x=smoothstep(.0007,.005,inset)*(1-smoothstep(.012,.028,length(delta)));
    }
    o.propClip.y=1; // Procedural silhouette, absent from the game's depth prepass.
    o.uv=float2(inkSites[base].w,inkSites[base+1].w);
    return o;
}
DropIn WorldDropVS(uint vid:SV_VertexID,uint id:SV_InstanceID) {
    DropIn o=(DropIn)0;
    // Split each octant into four triangles. Shared edge positions
    // come from the same normalized pair of axes in both octants.
    uint oct=vid/12, tri=(vid/3)%4, corner=vid%3;
    float3 signs=float3(oct&1, (oct>>1)&1, (oct>>2)&1)*2-1;
    uint axis=tri==3?corner:tri;
    float3 v=float3(axis==0,axis==1,axis==2);
    float3 normal=signs*(tri==3?(1-v)*.70710678:
                  (corner==0?v:(v+(corner==1?v.zxy:v.yzx))*.70710678));
    float3 p,tint,dir;
    float radius,alpha,stretch;
    if (id<192) {
        // Chamber spray is independent of the crystal selection. Bursts
        // break into smaller drops as they fall through the pipe gap.
        float3 seed=dropSeed(float3(id+1,33,78));
        float rate=.82+.38*seed.z;
        float tick=g_time*rate+seed.x;
        float t=frac(tick);
        float3 r=dropSeed(float3(id+3,17,floor(tick)));
        float angle=r.y*6.2831853;
        float3 radial=float3(cos(angle),0,sin(angle));
        if (id<112) {
            bool blue=id>=56;
            float3 start=blue?float3(-97.70,17.58,-5.86):float3(-112.84,15.54,14.04);
            float3 vel=radial*(.48+1.24*r.z)+(blue?float3(1.19,2.8,1.8):float3(2.62,.55,-.72));
            vel.y+=1.65*r.x;
            float age=t/rate;
            p=start+age*(vel-float3(0,4.905*age,0));
            dir=unitVector(vel-float3(0,9.81*age,0));
            stretch=1.15+1.1*r.x;
            tint=blue?float3(.22,.61,1):float3(.55,1,.36);
            radius=.012+.033*seed.y;
            alpha=.9*smoothstep(14.88,15.22,p.y);
        } else {
            // Airborne paint beads above the steam vents.
            float side=(id&1)?1:-1;
            float3 start=float3(-104,15.7,10)+float3(.894,0,-.448)*(side*1.76)+float3(.448,0,.894)*2.65;
            p=start+radial*(.33+t*.65)+float3(.21*sin(t*7+angle),t*(1.3+2.5*r.x),0);
            dir=float3(0,1,0);
            tint=fallsSpectrum(2+side*(.5+1.42*r.z));
            radius=.011+.039*seed.y;
            stretch=1.34;
            alpha=.75;
        }
        alpha*=smoothstep(0,.09,t)*(1-smoothstep(.62,1,t));
    } else {
        // Anchor airborne glints to real mineral clusters. Use spatial
        // seeds so reordering the light bank cannot teleport the glints.
        uint slot=(id-192)/8;
        CrystalLight gem=crystals[slot];
        float3 seed=dropSeed(gem.center.xyz+float(id%8)*1.17);
        float t=frac(g_time*(.17+.13*seed.z)+seed.y);
        float a=6.2831853*seed.x+t*1.7;
        float range=clamp(gem.center.w*.18,.65,2.5);
        p=gem.center.xyz+float3(cos(a),t*1.8-.65,sin(a))*range;
        tint=sqrt(saturate(gem.energy.xyz));
        radius=.014+.031*seed.y;
        stretch=1.35;
        dir=float3(0,1,0);
        alpha=saturate(dot(gem.energy.xyz,float3(.35,.35,.35)))*sin(3.14159265*t)*(.54+.44*sin(t*13+a));
    }
    float3 eye=worldEye.xyz-p;
    float dist=length(eye);
    alpha*=smoothstep(.6,2.4,dist)*(1-smoothstep(26,42,dist));
    float3 along=dir*dot(dir,normal);
    float3 vertex=p+radius*(normal+along*(stretch-1));
    o.pos=mul(float4(vertex,1),worldClip);
    o.axis=normal+along*(rcp(stretch)-1);
    o.eye=eye;
    o.pigment=float4(tint,alpha);
    return o;
}
float4 WorldDropPS(DropIn p):SV_Target {
    float3 N=unitVector(p.axis);
    float3 V=unitVector(p.eye);
    float face=dot(N,V);
    clip(face);
    float3 L=unitVector(float3(-.38,.83,.42));
    float sheen=pow(saturate(dot(N,unitVector(L+V))),10);
    float edge=fifth(1-saturate(face));
    float3 dye=p.pigment.rgb*(.39+.48*saturate(dot(N,L))+.31*pow(saturate(dot(-N,L)),3));
    return float4(dye+.32*edge+.12+.8*sheen,p.pigment.a*(.76+.24*edge));
}

// The four side paths alone can be blocked on a roofless street.
// Start taking away skylight when upward paths are blocked too.
float skyVisibility(float3 at,float edge,float outside) {
    float roof=skyCover.SampleLevel(fieldSampler,at,0).a;
    return lerp(outside,1-smoothstep(.28,.96,roof),1-smoothstep(15.,22.,edge));
}
static const uint ALL_LIGHTS=0, KEY_ONLY=1, POINT_LIGHTS=2;
static const uint KEY_CRYSTALS=3, DAY_ONLY=4, POINT_ONLY=5, MIXED=6, WINDOW_LIGHTS=7, MIXED_TUBES=8;
float3 worldSurface(PSIn p,float3 normal,float3 pigment,float polish,float metal,float3 emission,bool character,uint lightingMode,float finish) {
    // See WorldLighting::sceneryLights for the dispatch checks.
    // The specialized programs compile out inactive light types for the
    // entire view. The original per-draw texture flags stay in shadeSurface.
    // Specializations omit empty light lists. Active sources always run
    // the same equations and retain the original order of accumulation.
    bool keyOnly=lightingMode==KEY_ONLY || lightingMode==KEY_CRYSTALS || lightingMode==DAY_ONLY;
    bool pointOnly=lightingMode==POINT_LIGHTS || lightingMode==POINT_ONLY;
    bool hasFluidList=lightingMode==ALL_LIGHTS || lightingMode==KEY_ONLY || lightingMode==POINT_LIGHTS || lightingMode==MIXED_TUBES;
    bool mixed=lightingMode==ALL_LIGHTS || lightingMode==MIXED || lightingMode==WINDOW_LIGHTS || lightingMode==MIXED_TUBES;
    uint enabled=lightingMode!=ALL_LIGHTS?131071u:features;
    float viewMode=lightingMode!=ALL_LIGHTS?0:g_sun_dir.z;
    float3 N=unitVector(normal);
    if (viewMode==2) return .5+.5*unitVector(p.world_nrm);
    if (viewMode==3) return .5+.5*N;
    float overhead=1;
    [branch] if (character) overhead=actorSelfVisibility(p.world_pos,unitVector(p.world_nrm));
    if (viewMode==13) return overhead.xxx;
    float3 edgeDist=abs(p.world_pos-worldEye.xyz);
    float edge=max(edgeDist.x,max(edgeDist.y,edgeDist.z));
    // Leave space for snap, grazing rays and trilinear footprints so
    // no tap can filter across the packed X seam.
    FieldLocation field={fieldUV(p.world_pos,0),fieldUV(p.world_pos,1),smoothstep(7.0,8.9,edge)};
    float fade=indirect.w>=0?1-smoothstep(17.5,20.0,edge):0;
    float3 receiver=p.world_nrm;
    if ((shaderFlags&~4224u)==0x110000u) receiver=mul(float4(receiver,0),g_world).xyz;
    receiver=dot(receiver,receiver)>.001?unitVector(receiver):N;
    float cover=0;
    [branch] if (fade>0 && (enabled&32))
        cover=fieldCover(field,receiver)*fade*indirect.w;
    if (viewMode==14) return (1-saturate(cover)).xxx;
    // Blend to the authored receiver beyond the volume. Colorless vertices
    // carry no baked information. Never tint adjacent surfaces from them.
    float3 baked=saturate(p.color.rgb);
    float bakedY=dot(baked,float3(.21,.72,.07));
    float bakedLight=(shaderFlags&4)?smoothstep(.025,.46,bakedY):1;
    float skyAccess=1;
    float3 returnLight=0;
    [branch] if (indirect.w>=0) {
        float3 at=field.roomUV+receiver*(.62/48.);
        float4 transport=skyCover.SampleLevel(fieldSampler,at,0);
        float range=1-smoothstep(15.,22.,edge);
        skyAccess=lerp(bakedLight,1-smoothstep(.28,.96,transport.a),range);
        returnLight=transport.rgb*range;
    }
    // The fallback is daylight. A real authored key can illuminate an
    // enclosed set independently of the sky. Both respect the shadow map.
    float day=lerp(1,skyAccess,emitters[0].energy.w);
    float shadow=0;
    [branch] if (day>0) shadow=day*sunVisibility(p.world_pos,N);
    [branch] if (shadow>0 && fade>0 && dot(receiver,emitters[0].source.xyz)>.02) {
        // The sun map holds the nearest roof. Local rays can still find
        // armor or furniture between that roof and the receiver.
        float blocked=fieldShadow(field,receiver,unitVector(emitters[0].source.xyz),10);
        shadow=min(shadow,day*(1-.90*fade*blocked));
    }
    if (viewMode==4) return shadow.xxx;
    if (viewMode==5) shadow=1;
    // Interpret local albedo relief on painted masonry as shallow bevels.
    // Surface gradients are in scene units and roll off with the pixel footprint.
    if ((shaderFlags&4) && (enabled&128) && g_camera_pos.w<1) {
        float3 dx=ddx(p.world_pos),dy=ddy(p.world_pos);
        float3 ax=cross(dy,N),ay=cross(N,dx);
        float det=dot(dx,ax);
        float height=dot(pigment,float3(.24,.65,.11));
        float3 slope=(ddx(height)*ax+ddy(height)*ay)*sign(det)/max(.000001,abs(det));
        float relief=(1-g_camera_pos.w)*(1-smoothstep(.08,.35,max(length(dx),length(dy))));
        N=unitVector(N-relief*.047*slope*rsqrt(1+.12*dot(slope,slope)));
        float polishMask=smoothstep(.15,.77,height);
        polish=lerp(lerp(.14,.69,polishMask)*.72+.28*polish,polish,g_camera_pos.w);
    }
    float3 V=unitVector(g_camera_pos.xyz-p.world_pos);
    // On a rounded silhouette the interpolated shading normal may point
    // just behind the eye plane. Reflect only its view component so the
    // lateral direction stays continuous as the camera crosses grazing.
    if (character) N-=2*min(0,dot(N,V))*V;
    float cosineV=saturate(dot(N,V));
    // Blend continuously through the grazing band. A hard floor creates a
    // visible contour across large animated triangles during deformation.
    float nv=character?sqrt(lerp(.17*.17,1.,cosineV*cosineV)):max(.015,cosineV);
    float3 base=pow(saturate(pigment),2.2);
    bool fabric=finish==1 || finish==9;
    if (fabric) polish=0;
    float rough=lerp(.84,.23,saturate(polish));
    float a2=rough*rough*rough*rough;
    float3 f0=lerp(.035,base,metal);
    float3 sky=float3(.095,.14,.30), ground=float3(.13,.062,.038);
    float3 room=g_sun_color.w>0?g_sun_color.rgb:float3(1,1,1);
    if (character) {
        sky=lerp(sky,float3(.20,.19,.19)*room,.68);
        ground=lerp(ground,.13*room,.64);
    }
    // Large painted planes follow the smooth mesh under the fine surface
    // normals. Facing and contact stay fixed when the camera turns.
    bool painted=sceneKey.w>0;
    float3 plane=unitVector(lerp(N,receiver,.72));
    float facing=dot(plane,emitters[0].source.xyz);
    float litPlane=smoothstep(-.34,.61,facing)*shadow;
    if (painted) {
        float fill=character?.47:1;
        sky=lerp(sky,.32*sceneSky.rgb*sceneSky.rgb+.035,fill);
        ground=lerp(ground,.21*sceneBounce.rgb*sceneBounce.rgb+.019,fill);
    }
    // A little palette color keeps silhouettes readable in deep shade.
    // Only environmental terms follow exposure. Emissive materials, real
    // lamps, magic and fluid lighting retain their own intensity.
    float exposure=lerp(character?.53:.30,1,skyAccess);
    sky*=exposure;
    ground*=exposure;
    float3 ambientEnergy=lerp(ground,sky,saturate(.5+.5*N.y))+.13*saturate(indirect.rgb);
    // The game's neutral vertex value is 0.5. Keep the local bounce
    // proportional to the painted light, including its hue.
    // Preserve the hue of painted pools even beside a daylight opening.
    // Suppress the neutral vertex floor without flattening bright accents.
    if (shaderFlags&4) {
        float accent=smoothstep(.18,.68,bakedY);
        ambientEnergy+=baked*(.24+.55*baked)*(1-skyAccess*(1-.32*accent));
    }
    float3 result=base*ambientEnergy*(1-metal)*lerp(.65,1,shadow);
    float3 R=reflect(-V,N);
    float3 env=lerp(ground,sky,smoothstep(-.28,.42,R.y));
    // Rough character materials scatter grazing light over a wide lobe.
    // Use the same roughness-limited response for reflected sky and rim.
    float grazing=fifth(1-nv);
    float rim=character?grazing*(1-rough):grazing;
    if (!fabric) result+=env*(f0+(1-f0)*rim)*(1-.75*rough);
    float ambientVisibility=1-.79*saturate(cover);
    result*=ambientVisibility;
    float3 air=0;
    float3 furnace=0;
    float viewLength=length(g_camera_pos.xyz-p.world_pos);
    // Intersect three world-space slabs and the receiver's radial shell.
    // Preserve the original source order through handoffs.
    uint4 bins=uint4(clamp(float4(p.world_pos-worldEye.xyz,viewLength)*.5+float4(32,32,32,0),0,63));
    // Key-only scenes can shade the directional light without any slab
    // lookups or dynamic emitter indexing. Fluid and crystal bins follow.
    uint litSources=shadow>0?1u:0u;
    if (!keyOnly) litSources=lightBins[bins.x].x & lightBins[bins.y].y &
        lightBins[bins.z].z & lightBins[bins.w].w & (32766u|litSources);
    [loop] while (litSources) {
        uint i=keyOnly?0:firstbitlow(litSources);
        litSources&=litSources-1;
        Emitter e=emitters[i];
        if (keyOnly || pointOnly) e.source.w=i==0?3:5;
        // Blend after source compression so overlapping bright lights cannot flare.
        float intensity=lightIntensity[i];
        float3 L;
        float3 energy=radianceAt(e,p.world_pos,L);
        // Light data arrives in game units. Compress each source before
        // accumulation to preserve the local hue of bright emitters.
        energy/=1+.55*max(energy.r,max(energy.g,energy.b));
        energy*=i==0?shadow*1.42:.78;
        // Estimate blocker influence before the temporal handoff. Two
        // half-weight copies of a lamp must see exactly the same occluders
        // as the original, even when their shared output is nearly dark.
        float strength=dot(energy,energy);
        energy*=intensity;
        [branch] if (i>0 && fade>0 && strength>.0001 && dot(receiver,L)>.02) {
            float reach=e.source.w==3?10:length(e.source.xyz-p.world_pos);
            float blocked=fieldShadow(field,receiver,L,reach);
            energy*=1-fade*blocked*smoothstep(.0001,.001,strength)*.92;
        }
        // Warm key and cool reflected sky stay separate in penumbrae.
        if (i==0) {
            float3 key=float3(1.45,1.06,.72);
            if (painted) {
                float3 hue=.19+1.44*sceneKey.rgb;
                key=lerp(key,hue*(.74+.51*litPlane),character?.38:1);
            }
            energy*=key;
        }
        float nl=saturate(dot(N,L));
        float3 H=unitVector(V+L);
        float nh=saturate(dot(N,H)),lh=saturate(dot(L,H));
        float den=nh*nh*(a2-1)+1;
        float D=a2/(3.141593*den*den);
        float visibility=.5/max(.0001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
        float3 F=fabric?0:f0+(1-f0)*fifth(1-lh);
        float retro=2*rough*lh*lh-.5;
        float diffuseResponse=(1+retro*fifth(1-nl))*(1+retro*fifth(1-nv));
        result+=energy*nl*((1-F)*(1-metal)*base*diffuseResponse+D*visibility*F);
        if (enabled&8) {
            float clear=exp2(115*(nh-1));
            result+=energy*nl*clear*(.035+.19*fifth(1-lh))*polish;
        }
        if (enabled&4096) result+=base*energy*.065*saturate(1-abs(dot(N,L)));
    }
    if (enabled&8192) result+=base*ambientEnergy*.3*ambientVisibility;
    if (fabric) result+=base*.36*(1-nv)*(1-nv)*ambientVisibility*exposure;
    else if (enabled&4) result+=sky*rim*.38*ambientVisibility;
    if (painted) {
        // Vary the sky reflection continuously with surface orientation.
        float3 cool=sceneSky.rgb;
        float3 warm=sceneKey.rgb;
        float wrap=(1-litPlane)*saturate(.66+.34*plane.y);
        float3 chroma=lerp(.51+.73*cool,.65+.46*warm,litPlane);
        float weight=character?.26:.72;
        result*=lerp(1,chroma,weight);
        float halfTone=saturate(.5+.5*facing);
        float3 tint=lerp(cool,warm,halfTone*shadow);
        float shelf=smoothstep(-.21,.46,plane.y);
        float3 skyWash=.26*cool*wrap+.24*halfTone*warm*shadow;
        float3 floorWash=sceneBounce.rgb*(1-shelf)*.12;
        result+=base*(skyWash+floorWash)*(1-metal)*ambientVisibility*weight*exposure;
        float turn=1-saturate(dot(plane,V));
        float stroke=smoothstep(.43,.89,turn)*(.24+.76*shelf);
        float gleam=smoothstep(-.18,1,R.y)*.42;
        float strength=character?.48:1;
        float3 reflected=stroke*tint*(fabric?.016:.022+.073*polish)
                        +gleam*sceneHaze.rgb*(fabric?0:.035*polish*polish+.09*metal);
        result+=strength*ambientVisibility*reflected*exposure;
        // Floatyard's Alice house. These four authored warm lights are
        // baked into the retail set and missing on moving receivers.
        [branch] if (sceneAccent.w>0 && all(abs(p.world_pos-float3(-35,34,-66))<float3(26,24,32))) {
            const float4 lamps[4]={float4(-39.054,46.890,-57.047,20),
                float4(-31.560,49.410,-70.167,20),float4(-31.242,30.124,-64.044,5),
                float4(-31.946,18.817,-77.397,4)};
            const float4 rgb[4]={float4(1,.282,.318,.35),float4(1,.239,.086,.35),
                float4(1,.208,.341,.65),float4(1,.208,.341,.45)};
            [loop] for (int i=0;i<4;i++) {
                float3 v=lamps[i].xyz-p.world_pos;
                float dist=length(v);
                if (dist>=lamps[i].w) continue;
                float3 L=v/max(.001,dist);
                float gain=rgb[i].w*(1-smoothstep(i<2?12:1,lamps[i].w,dist));
                if (i<2) {
                    float3 axis=i==0?float3(-.365,-.549,-.752):float3(-.180,-.977,-.112);
                    gain*=smoothstep(.423,.985,dot(-L,axis));
                }
                if (fade>0 && dot(receiver,L)>.02)
                    gain*=1-.87*fade*fieldShadow(field,receiver,L,dist);
                float lit=saturate(dot(N,L)*.8+.2);
                float highlight=fabric?0:exp2(32*(saturate(dot(R,L))-1));
                result+=rgb[i].rgb*rgb[i].rgb*gain*ambientVisibility*
                    (base*(.19+1.5*lit)*(1-metal)+highlight*(.1+.32*polish));
            }
        }
        // Stationary light pools over the hand-picked set pieces. Use
        // the same blocker field as the lamps and preserve contact shadows.
        float3 delta=scenePool.xyz-p.world_pos;
        float d2=dot(delta,delta);
        [branch] if (d2<scenePool.w*scenePool.w) {
            float3 L=unitVector(delta);
            float reach=d2/(scenePool.w*scenePool.w);
            float power=(1-reach)*(1-reach)/(1+3*reach);
            [branch] if (fade>0 && dot(receiver,L)>.02)
                power*=1-.87*fade*fieldShadow(field,receiver,L,sqrt(d2));
            float turnLight=saturate(.18+.82*dot(N,L));
            float spec=fabric?0:exp2(lerp(8,60,polish)*(saturate(dot(R,L))-1));
            float3 glow=sceneAccent.rgb*sceneAccent.rgb;
            float3 light=base*(.29+2.45*turnLight)*(1-metal)
                +spec*(.06+.32*polish)+.048*stroke*turnLight;
            result+=light*glow*(power*ambientVisibility);
        }
    }
    result+=max(0,emission);
    if (enabled&1) {
        float opticalDepth=min(viewLength,4000)*.00018;
        float3 mist=sky*.55+emitters[0].energy.rgb*.48*day*fifth(saturate(dot(-V,unitVector(emitters[0].source.xyz))));
        result=lerp(mist,result,exp2(-opticalDepth));
        if (painted) {
            // Paint successively cooler, lower-contrast backdrop planes.
            // Keep the near silhouettes, hot sources and HUD clear.
            float farPlane=saturate((viewLength-5)*sceneHaze.w);
            float veil=.24*farPlane*farPlane*(3-2*farPlane);
            float3 horizon=.30*sceneHaze.rgb*sceneHaze.rgb*exposure;
            result=lerp(result,horizon+max(0,emission),veil);
        }
    }
    // The game will apply its own bloom and display curve after the
    // opaque handoff. Reserve highlight headroom for those passes.
    float enclosure=lerp(.34,1,bakedLight);
    if (character) {
        // Soft sky wrap and grazing highlights keep dark velvet readable
        // against cool stone. The floor receives the corresponding key.
        float edge=rim;
        float3 back=unitVector(emitters[0].source.xyz+float3(0,.35,0));
        // Cool skylight and broad neutral fill retain white fabric in shade.
        float wrap=saturate(.55+.45*dot(N,back));
        result+=lerp(1,ambientVisibility,.59)*(base*((.14+.23*room)*exposure+sky*(.65+wrap)*lerp(.38,1,overhead)+ground*.4)+(.022+.24*edge)*sky*wrap);
    }
    float visibility=character?1:actorVisibility(p.world_pos,N);
    // Integrate the lamps along the visible ray. Process them after
    // the BRDF and material response so the cone calculation does not
    // keep the surface-lighting temporaries live in the common loop.
    if (!keyOnly) {
        uint airSources=(enabled&2)?emitters[0].identity.y:0;
        [loop] while (airSources!=0) {
            uint i=firstbitlow(airSources);
            airSources&=airSources-1;
            Emitter e=emitters[i];
            float intensity=lightIntensity[i];
            // Integrate a finite radial scattering lobe along the visible ray.
            float3 toLight=e.source.xyz-g_camera_pos.xyz;
            float along=dot(toLight,-V);
            float3 off=toLight+V*along;
            float radius=e.source.w>=5?max(.1,.24*(e.falloff.w+5)):22;
            float scale=rsqrt(dot(off,off)+radius*radius);
            // Integral of a smooth finite scattering profile along the
            // view segment. Its primitive t/sqrt(1+t^2) avoids two atan calls.
            float2 limits=float2(viewLength-along,along)*scale;
            float2 integral=limits*rsqrt(1+limits*limits);
            float path=1.42*(integral.x+integral.y);
            [branch] if (mixed && (e.source.w==6 || (e.source.w==4 && e.cone.w>0))) {
                path=1.42*beamIntegral(e,-V,off,scale,float2(-limits.y,limits.x),
                    float2(-integral.y,integral.x));
            }
            air+=intensity*min(3,max(0,e.energy.rgb))*(.032*radius*scale*path)*saturate(radius*scale);
        }
    }
    // Resolve the luminous veins independently of the room's selected
    // lamps. A finite emitter softens the terminator on rough rock and
    // widens its specular image on the rails as the viewer approaches.
    uint pages=0xffff;
    bool hasGems=!pointOnly && lightingMode!=DAY_ONLY && lightingMode!=WINDOW_LIGHTS && emitters[0].identity.z;
    if (lightingMode==MIXED_TUBES && (hasGems || fluidCounts.x)) {
        uint cell=(bins.z>>1)*32+(bins.y>>2)*2+(bins.x>>5);
        pages=(lightPages[cell][(bins.x>>3)&3]>>((bins.x&4)*4))&65535;
    }
    [branch] if (hasGems && (pages&3840)) {
        uint4 sets=crystalBins[bins.x] & crystalBins[64+bins.y] &
                   crystalBins[128+bins.z] & crystalBins[192+bins.w];
        float3 spill=0;
        // Cross-fade slots share the slab masks. Unused slots have zero
        // radius and fail the same sphere test as a broad-phase miss.
        [loop] for (uint bank=0;bank<8 && bank*32<emitters[0].identity.z;++bank) {
            uint bits=sets[bank&3];
            [loop] while (bits) {
                uint id=bank*32+firstbitlow(bits);
                bits&=bits-1;
                CrystalLight gem=crystals[id];
                float3 d=gem.center.xyz-p.world_pos;
                float d2=dot(d,d), range2=gem.center.w*gem.center.w;
                if (d2>=range2) continue;
                float distance=sqrt(max(.0001,d2));
                float3 L=d/distance;
                float core=gem.energy.w;
                float window=1-d2/range2;
                float flux=window*window*24*core*core/(d2+2.25*core*core);
                float nl=dot(N,L);
                float wrap=.23+.38*saturate(core/distance);
                float diff=saturate((nl+wrap)/(1+wrap));
                float block=1;
                [branch] if (fade>0 && flux>.03 && dot(receiver,L)>.02) {
                    float hit=fieldShadow(field,receiver,L,max(0,distance-core));
                    block-=.92*fade*hit*smoothstep(.03,.18,flux);
                }
                float3 power=gem.energy.rgb*flux*block;
                float size=core/(core+distance);
                float lobe=exp2((saturate(dot(R,L))-1)*lerp(6,76,polish)/(1+12*size*size));
                float3 reflection=fabric?0:lobe*(.045+.23*polish+.36*grazing)*lerp(1,base,metal);
                spill+=power*((base*(1-metal)*diff+reflection*saturate(3*diff))
                    +base*.085*ambientVisibility+(character?.16*rim*diff:0));
                if (enabled&2) {
                    // Only integrate the visible portion of the glow volume.
                    float3 nearest=d-V*clamp(dot(d,V),0,viewLength);
                    float halo=core*core/(dot(nearest,nearest)+core*core);
                    air+=gem.energy.rgb*(.22*window*window*halo*halo+.008*window*halo);
                }
            }
        }
        result+=spill*lerp(.40,1,ambientVisibility)/lerp(.54,1,enclosure);
    }
    // Finite luminous cylinders. Evaluate the diffuse source at the nearest
    // point on the fluid and the reflection where the reflected ray passes
    // closest to its axis. Glass highlights stay extended along the tube.
    [branch] if (hasFluidList && fluidCounts.x) {
        // Closest approach between the discharge and the visible portion
        // of the eye ray. A receiver behind the arc can be outside its
        // lighting bins. Fade at foreground silhouettes and near the lens.
        [branch] if (lightingMode!=MIXED_TUBES && fluidCounts.z && (enabled&2)) {
            FluidLight bolt=fluids[0];
            float3 start=bolt.origin.xyz-g_camera_pos.xyz;
            float3 segment=bolt.segment.xyz;
            float3 across=segment-V*dot(segment,V);
            float along=saturate(-dot(start,across)/max(.00001,dot(across,across)));
            float ray=clamp(-dot(start+along*segment,V),0,viewLength);
            along=saturate(-dot(start+ray*V,segment)*bolt.segment.w);
            float3 q=start+along*segment;
            ray=-dot(q,V);
            float3 separation=q+ray*V;
            float r2=dot(separation,separation);
            float halo=.017*exp2(-54*r2)+.0036*exp2(-6*r2);
            air+=bolt.energy.rgb*halo*smoothstep(.04,.52,ray)*smoothstep(-.02,.16,viewLength-ray);
        }
        float3 spill=0;
        uint activePages=pages&63;
        [loop] for (uint start=0; lightingMode==MIXED_TUBES ? activePages!=0 : start<fluidCounts.x; start+=32) {
            uint baseLight=start;
            if (lightingMode==MIXED_TUBES) {
                baseLight=firstbitlow(activePages)*32;
                activePages&=activePages-1;
            }
            uint4 slab=bins+baseLight*2;
            uint bits=fluidBins[slab.x].x & fluidBins[slab.y].y &
                      fluidBins[slab.z].z & fluidBins[slab.w].w;
            [loop] while (bits) {
                uint id=baseLight+firstbitlow(bits);
                bits&=bits-1;
                FluidLight f=fluids[id];
                float3 d=f.origin.xyz-p.world_pos, axis=f.segment.xyz;
                float t=saturate(-dot(d,axis)*f.segment.w);
                float3 delta=d+t*axis;
                float d2=dot(delta,delta);
                float window=1-d2*f.origin.w;
                if (window<=0) continue;
                float dist=sqrt(max(.0001,d2)), core=f.energy.w;
                float3 L=delta/dist;
                float flux=window*window*core*core/(d2+core*core);
                float wrap=.22+.43*saturate(core/dist);
                float diff=saturate((dot(N,L)+wrap)/(1+wrap));
                float block=1;
                [branch] if (fade>0 && flux>.01 && dot(receiver,L)>.02)
                    block-=.94*fade*fieldShadow(field,receiver,L,max(0,dist-core))*smoothstep(.01,.055,flux);
                float3 power=f.energy.rgb*(flux*block);
                float3 tangent=axis-R*dot(axis,R);
                float3 h=d+axis*saturate(-dot(d,tangent)/max(.0001,dot(tangent,tangent)));
                float spec=saturate(dot(R,h)*rsqrt(max(.0001,dot(h,h))));
                float size=core/(core+dist);
                float lobe=exp2((spec-1)*lerp(8,100,polish)/(1+14*size*size));
                float3 shine=fabric?0:lobe*(.04+.24*polish+.38*grazing)*lerp(1,base,metal);
                // Both ends of the arc bloom against nearby surfaces. The
                // contact term survives a tip exactly on the receiver plane.
                [branch] if (lightingMode!=MIXED_TUBES && id<fluidCounts.z) {
                    float3 tip=d+axis;
                    float ends=exp2(-2.6*dot(tip,tip))+.62*exp2(-3.4*dot(d,d));
                    float3 scatter=lerp(float3(.025,.045,.064),base,.68);
                    float rimLight=character?(.12+.58*rim)*diff:0;
                    float3 reflection=fabric?0:(.035+.16*polish+.19*grazing)*lobe*saturate(2*diff);
                    spill+=power*(scatter*(.16*ambientVisibility+.52*diff)+reflection+rimLight
                        +ends*(.085+.32*base));
                }
                // Light scattered inside the relief, confined to the six
                // sockets. Keep external illumination on the regular BRDF.
                if (lightingMode!=MIXED_TUBES && id-(fluidCounts.z+fluidCounts.y)<fluidCounts.w) {
                    float heat=exp2(-2.6*d2/(core*core));
                    // Keep the hot core out of the diffuse enclosure curve.
                    // Only the relief can acquire white-hot highlights.
                    if (finish==6) {
                        float ember=saturate((emission.r-emission.b)*2.2);
                        furnace+=heat*(.14+.86*ember)*float3(.68,.44,.115);
                    }
                    spill+=power*(.058+.13*heat)*float3(1,.86,.42);
                }
                spill+=power*(base*((1-metal)*diff+.072*ambientVisibility)
                    +shine*saturate(3*diff)+(character?.18*rim*diff:0));
            }
        }
        result+=spill*lerp(.42,1,ambientVisibility);
    }
    [branch] if (!pointOnly && lightingMode!=DAY_ONLY && lightingMode!=WINDOW_LIGHTS && emitters[0].identity.w) {
        // Chamber frame. +Z points from the falls towards the threshold.
        float3 d=p.world_pos-float3(-104,15,10);
        float3 U=float3(.894,0,-.448), W=float3(.448,0,.894);
        float x=dot(d,U), z=dot(d,W), y=d.y;
        float nearRoom=1-smoothstep(12,22,max(abs(x),max(abs(y)*.81,abs(z+2)*.88)));
        float3 head=p.world_pos-float3(-121,27,-31);
        float hx=dot(head,U), hz=dot(head,W);
        float distant=1-smoothstep(12,24,max(abs(hx)*.72,max(abs(hz),abs(head.y)*.73)));
        float zone=max(nearRoom,distant);
        [branch] if (zone>0) {
            // Narrow primary, broad cool fill. Two side sources light
            // the reliefs with their own paint and thinner colors.
            float3 n=float3(dot(N,U),N.y,dot(N,W));
            float3 r=float3(dot(R,U),R.y,dot(R,W));
            float3 lighting=0;
            float3 edgeLight=0;
            [branch] if (nearRoom>0) {
                float3 beam=unitVector(float3(-x*.24-1,10-y,-z-6));
                float spectrum=2+.5*x+.055*(z+2);
                float3 tint=fallsSpectrum(spectrum);
                float pool=exp2(-.023*x*x-.008*(z+1)*(z+1));
                float3 axis=unitVector(U*beam.x+float3(0,beam.y,0)+W*beam.z);
                float blocked=0;
                [branch] if (fade>0 && pool>.04 && dot(receiver,axis)>0)
                    blocked=fade*fieldShadow(field,receiver,axis,8);
                float ripple=sin(4.1*x+.57*y+.81*z+.48*sin(z*2.3+g_time)+g_time*.72);
                float caustic=pow(saturate(.5+.5*ripple),6);
                float3 sun=(tint+.16)*pool*(1-.87*blocked)*(2.3+.96*caustic);
                float3 fill=lerp(float3(.075,.92,.57),float3(.16,.36,1),smoothstep(-5,5,x));
                float3 delta=float3((x<0?-8:8)-x,4.7-y,-7-z);
                float3 side=unitVector(delta);
                float3 bounce=fill*(65/(7+dot(delta,delta)));
                float3 paint=sun*saturate(.19+dot(n,beam))+bounce*saturate(.28+dot(n,side));
                // Brass grate and ring receive warm reflected light below
                // the cool overhead beam. Keep the actor and wall contacts.
                float3 brass=float3(1,.33,.064)*exp2(-.06*x*x-.09*z*z-.25*y*y);
                paint+=brass*(.25+1.9*saturate(n.z+.36*n.y));
                float3 shine=sun*exp2((saturate(dot(r,beam))-1)*lerp(7,36,polish));
                shine+=bounce*exp2((saturate(dot(r,side))-1)*16);
                lighting=nearRoom*(paint*base+shine*(fabric?0:.045+.18*polish));
                if (character) edgeLight=nearRoom*rim*(.14+.46*pool)*tint;
                if (enabled&2) {
                    // Integrate only to the first visible surface. The shaft
                    // widens toward the floor and remains stationary on pans.
                    float3 lightAxis=unitVector(W*.68+float3(.12,-1,0));
                    float3 to=d-float3(0,1,0);
                    float3 a=to-lightAxis*dot(to,lightAxis);
                    float3 b=V-lightAxis*dot(V,lightAxis);
                    float t=clamp(-dot(a,b)/max(.001,dot(b,b)),0,viewLength);
                    float3 h=to+t*V;
                    float u=dot(h,U), depth=dot(h,W);
                    float shaft=exp2(-u*u*.031-dot(a+t*b,a+t*b)*.056)
                        *smoothstep(-1,6,h.y)*(1-smoothstep(10,19,h.y));
                    float ray=.68+.32*sin(4.7*u+.42*depth+.35*sin(2*u+g_time*.3));
                    air+=nearRoom*shaft*(.078*ray)*fallsSpectrum(2+u*.46);
                }
            }
            [branch] if (distant>0) {
                float3 mist=fallsSpectrum(2+hx*.149);
                float3 crown=unitVector(float3(.25-hx*.06,1,.56));
                float3 relief=mist*(2.2*saturate(.32+dot(n,crown))+.48)
                    +float3(.8,.41,.22)*saturate(n.z-.54*n.y);
                lighting+=distant*relief*base;
                if (enabled&2) air+=distant*mist*(.024+.043*smoothstep(0,10,head.y));
            }
            result*=1-.26*zone;
            result+=lighting*(.3+.7*ambientVisibility)/lerp(.48,1,enclosure);
            result+=edgeLight;
        }
    }
    float3 incident=returnLight*base*(1-metal)*ambientVisibility*(1.32-.32*skyAccess);
    [branch] if ((lightingMode==ALL_LIGHTS || lightingMode==WINDOW_LIGHTS) && glassPlane[0].w>0) {
        [loop] for (uint pane=0;pane<6;pane+=2) {
            float4 rect=glassPlane[pane],axis=glassPlane[pane+1];
            if (!rect.w) break;
            float3 d=rect.xyz-p.world_pos;
            float dist2=dot(d,d);
            if(dist2>324) continue;
            float3 L;
            float beam=paneFootprint(d,axis.xyz,float2(rect.w,axis.w),L);
            float distanceToGlass=abs(dot(d,axis.xyz));
            float spread=rect.w*axis.w;
            float sky=spread/(spread+.20*dist2);
            float3 skyDir=unitVector(d);
            float occlusion=1;
            [branch] if (fade>0 && distanceToGlass>.45 && (sky>.03 || beam>.01)) {
                float3 ray=lerp(skyDir,L,beam);
                occlusion-=.94*fade*fieldShadow(field,receiver,ray,distanceToGlass-.4);
                // Sample the intervening room, stopping before the pane.
                [unroll] for (int j=1;j<=4;j++) {
                    float3 q=field.roomUV+(receiver*.30+ray*(distanceToGlass*(.2*j)))/48.;
                    if (all(q>.01) && all(q<.99))
                        occlusion*=1-.9*blockers.SampleLevel(fieldSampler,float3((1+q.x)*.5,q.yz),0)*smoothstep(2,4,distanceToGlass)*fade;
                }
            }
            float3 glaze=fabric?0:polish*(.08+.27*grazing)*exp2(20*(saturate(dot(R,skyDir))-1));
            float3 cool=float3(.53,.78,1)*(sky*2.35)*(base*saturate(.25+.75*dot(N,skyDir))+glaze);
            float3 warm=float3(1,.78,.43)*(beam*4.6)*(base*saturate(dot(N,L))+.18*glaze);
            incident+=occlusion*(cool+warm);
        }
    }
    [branch] if ((lightingMode==ALL_LIGHTS || lightingMode==POINT_LIGHTS) && fireRing.x>0) {
        // Nearest sector of the annular lava pool. The bank lights from
        // below and reflects in upward-facing metal along the rim.
        float3 P=p.world_pos;
        float radius=length(P.xz);
        float2 radial=P.xz/max(.001,radius);
        float2 nearest=radial*clamp(radius,fireRing.x,fireRing.z-3);
        float3 delta=float3(nearest.x,fireRing.y,nearest.y)-P;
        float3 L=unitVector(delta);
        float fall=rcp(1+.046*dot(delta,delta));
        float wave=.11*sin(dot(nearest,float2(.73,.31))+fireRing.w*4.712389)
                   +.08*sin(dot(nearest,float2(-.33,.42))+fireRing.w*6.911504);
        float3 coals=float3(1,.143,.012)*(1+wave);
        float hot=saturate(.42+.58*dot(N,L));
        float glint=fabric?0:exp2(10*(saturate(dot(R,L))-1))*(.19+.54*polish);
        float3 response=base*(.35+3.7*hot)+glint+.12*hot*rim;
        incident+=coals*fall*response*(.68+.32*ambientVisibility);
        // Lift the molten fractures in the painted rock, preserving their
        // original paths. Exclude characters and upper machinery.
        if (!character && radius>16) {
            float crack=smoothstep(.17,.55,pigment.r-max(pigment.g,pigment.b));
            furnace+=float3(.9,.42,.036)*crack*(1-smoothstep(5,13,P.y));
        }
        // Cool grazing spill down from overhead pipes separates the
        // upper silhouettes from the orange lower wall.
        float3 shaft=float3(-.38,.85,-.36);
        float3 offset=P-float3(-11,16,3);
        float3 lateral=offset-shaft*dot(offset,shaft);
        float cold=exp2(-.019*dot(lateral,lateral));
        float top=saturate(.32+.68*dot(N,shaft));
        float3 steel=float3(.115,.46,1);
        incident+=steel*(.36+cold*2.4)*(base*top+.13*rim*top);
        if (enabled&2) {
            float3 v=V-shaft*dot(V,shaft);
            float t=clamp(-dot(lateral,v)/max(.001,dot(v,v)),0,viewLength);
            float3 q=lateral+v*t;
            float beam=exp2(-.081*dot(q,q))*smoothstep(0,6,t)*smoothstep(0,7,viewLength-t);
            air+=steel*.077*beam;
            air+=coals*(.19*fall*smoothstep(8,22,radius)*smoothstep(6,22,viewLength));
        }
    }
    float3 linearRGB=max(0,(result*enclosure+incident)*visibility+air);
    float peak=max(linearRGB.r,max(linearRGB.g,linearRGB.b));
    float3 mapped=pow(linearRGB/(1.45+1.35*peak),1/2.2);
    return mapped+(1-mapped)*saturate(furnace);
}

// t6 stays independent of the paint projector during transitions.
// March in tangent texels, then refine the first crossing. Keep game depth
// intact and fade at distance to avoid crawling on the far wall.
float reliefUV(inout float2 uv,float3 eye) {
    float2 texel=_pad1;
    float footprint=max(length(ddx(uv)/texel),length(ddy(uv)/texel));
    float fade=g_camera_pos.w*(1-smoothstep(.8,2.4,footprint))*smoothstep(.06,.28,abs(eye.z));
    if (fade<.01) return 1;
    float2 ray=eye.xy*texel*(5.5*fade/max(.42,abs(eye.z)));
    float2 start=uv+.5*ray;
    float prev=1-g_material_field.SampleLevel(g_samp,start,0).r;
    float travel=0;
    [unroll] for(int i=1;i<=6;++i) {
        float t=i/6.0;
        float gap=1-t-g_material_field.SampleLevel(g_samp,start-ray*t,0).r;
        if(prev>0) travel=(i-1+saturate(prev/max(1e-5,prev-gap)))/6;
        prev=prev>0 ? gap : prev;
    }
    uv=start-ray*travel;
    return 1-.48*fade*smoothstep(.48,.97,travel);
}

// Converge the three World prop layouts before the lighting loop.
// Otherwise FXC embeds a full copy of lighting in each return path.
struct PropMaterial {
    float3 normal, emission;
    float polish, metal, cavity;
};
float4 propMaterial(inout PSIn p,out PropMaterial material) {
    material=(PropMaterial)0;
    float cavity=1;
    if (_pad1.x>0) {
        float3 v=unitVector(p.propEye);
        cavity=reliefUV(p.uv,float3(dot(v,unitVector(p.propTangent)),dot(v,unitVector(p.propBitangent)),dot(v,unitVector(p.world_nrm))));
    }
    material.cavity=cavity;
    bool fade=vertexMode==1;
    float4 albedo=closeColor(g_sourceColor,p.uv,g_albedo.Sample(g_samp,p.uv),131072u);
    float3 bump=2*g_normal.Sample(g_samp,p.uv).xyz-1;
    float3 n=normalize(bump.x*normalize(p.propTangent)+bump.y*normalize(p.propBitangent)+
                       bump.z*normalize(p.world_nrm));
    float3 illumination=p.propLight;
    float3 pointColor=0;
    float pointCosine=1;
    if (lightCount>=1 && p.propPoint.w>0) {
        float3 l=normalize(p.propPoint.xyz);
        pointColor=p.propPoint.w*float3(lights[3].lightVector.w,lights[3].color.w,lights[3].attenuation.w);
        illumination+=pointColor*saturate(dot(n,l));
        pointCosine=clamp(dot(n,normalize(l+normalize(p.propEye))),.001,1);
    }
    float2 ndc=p.propClip.xy/p.propClip.z;
    float4 screen=lights[0].attenuation;
    float2 shadowUV=(vertexMode==5 || vertexMode==6 || vertexMode==8)?ndc*screen.xy*float2(1,-.5)+screen.zw:
        ndc*float2(lights[0].lightVector.x,-.5*(fade?lights[1].lightVector.z:screen.z))+lights[0].color.xy;
    float4 shadowMap=(features&65536u)?0:g_shadow.Sample(g_clamp,shadowUV);
    float shadow=1-.6*shadowMap.a;
    float3 spotRGB[3]={float3(0,0,0),float3(0,0,0),float3(0,0,0)};
    float3 spotCosine=1;
    [unroll] for (uint i=0;i<3;++i) if (lightCount>i+1 && p.propSpot[i]>0) {
        // The cone uses world coordinates, while the normal map and
        // specular half-vector use the original object-space basis.
        float3 l=normalize(spots[i].local.xyz-(diffuse.xyz-p.propEye));
        spotRGB[i]=spots[i].color.rgb*(dot(spots[i].shadow.xyz,shadowMap.rgb)+spots[i].shadow.w)*p.propSpot[i];
        illumination+=spotRGB[i]*saturate(dot(n,l));
        spotCosine[i]=clamp(dot(n,normalize(l+normalize(p.propEye))),.001,1);
    }
    if (vertexMode==5 || vertexMode==6 || vertexMode==8) {
        float3 world=normalize(float3(dot(n,ambient.xyz),dot(n,emissive.xyz),dot(n,specular.xyz)));
        float2 q=(1+float2(dot(world,lights[0].lightVector.xyz),dot(world,lights[0].color.xyz)))*float2(.5,-.5);
        float3 state=lights[1].attenuation.xyz;
        float3 reflection;
        if (state.x!=0) {
            if (state.y!=0) reflection=state.z?g_orm.Sample(g_pointClamp,q).rgb:g_orm.Sample(g_pointClampU,q).rgb;
            else reflection=state.z?g_orm.Sample(g_pointClampV,q).rgb:g_orm.Sample(g_pointWrap,q).rgb;
        } else {
            if (state.y!=0) reflection=state.z?g_orm.Sample(g_clamp,q).rgb:g_orm.Sample(g_clampU,q).rgb;
            else reflection=state.z?g_orm.Sample(g_clampV,q).rgb:g_orm.Sample(g_samp,q).rgb;
        }
        if (vertexMode==8) {
            float4 coating=g_emission.Sample(g_samp,p.uv);
            float4 finish=lights[1].color;
            float3 pigment=albedo.rgb*finish.x;
            float power=lights[1].lightVector.x;
            float3 eye=unitVector(p.propEye);
            float grazing=pow(abs(1-dot(n,eye)),finish.y)*finish.z;
            float3 tint=coating.rgb*lights[1].lightVector.y;
            testOpacity(finish.w);
            if (features&65536u) {
                float metal=saturate(max(tint.r,max(tint.g,tint.b)));
                float3 bounce=reflection*coating.rgb*(.22+.12*saturate(grazing));
                material.normal=world;
                material.polish=coating.a;
                material.metal=metal;
                material.emission=bounce;
                return float4(pigment,finish.w);
            }
            float exponent=power*coating.a;
            float3 direct=pow(pointCosine,exponent)*pointColor;
            [unroll] for (uint j=0;j<3;++j) direct+=pow(spotCosine[j],exponent)*spotRGB[j];
            float cosine=clamp(dot(n,normalize(eye+lights[2].color.xyz)),.001,1);
            float3 highlight=direct*(1+grazing)+pow(cosine,power)*lights[2].lightVector.rgb;
            float3 lit=max(pigment*illumination,lights[2].attenuation.rgb);
            return float4((lit+highlight*tint+reflection*coating.rgb)*shadow,finish.w);
        }
        float3 mask=g_emission.Sample(g_samp,p.uv).rgb;
        float4 params=lights[1].lightVector;
        float power=lerp(albedo.a*params.x,params.z,mask.b);
        float strength=lerp(albedo.a*params.y,params.w,mask.b);
        strength=lerp(strength,params.w,mask.b);
        float cosine=clamp(dot(n,normalize(normalize(p.propEye)+lights[2].color.xyz)),.001,1);
        float3 spec=(pow(cosine,power)*lights[2].lightVector.rgb+pow(pointCosine,power)*pointColor+pow(spotCosine[0],power)*spotRGB[0]+pow(spotCosine[1],power)*spotRGB[1]+pow(spotCosine[2],power)*spotRGB[2])*strength;
        float3 base=albedo.rgb;
        if (vertexMode==6) base*=p.color.rgb;
        float4 glow=lights[2].attenuation;
        float3 lit=lerp(illumination,glow.rgb*base,mask.r*glow.a);
        lit*=lerp(1,lights[1].color.x,mask.b);
        float opacity=vertexMode==6?mask.g*p.color.a*lights[1].color.y:1;
        testOpacity(opacity);
        if (features&65536u) {
            float3 emitted=glow.rgb*mask.r*glow.a*base+reflection*mask.b*.22;
            material.normal=world;
            material.polish=lerp(albedo.a,.93,mask.b);
            material.metal=mask.b*.78;
            material.emission=emitted;
            return float4(base,opacity);
        }
        return float4((base*lit+spec+reflection*mask.b)*shadow,opacity);
    }
    float3 direction=fade?lights[2].color.xyz:lights[2].lightVector.xyz;
    float3 specColor=fade?lights[2].lightVector.xyz:lights[1].attenuation.xyz;
    float power=fade?lights[1].color.x:lights[1].lightVector.x;
    float strength=fade?lights[1].attenuation.x:lights[1].color.x;
    float a=vertexMode>=2?albedo.a:albedo.a*albedo.a;
    float cosine=clamp(dot(n,normalize(normalize(p.propEye)+direction)),.001,1);
    float3 spec=(pow(cosine,a*power)*specColor+pow(pointCosine,a*power)*pointColor+pow(spotCosine[0],a*power)*spotRGB[0]+pow(spotCosine[1],a*power)*spotRGB[1]+pow(spotCosine[2],a*power)*spotRGB[2])*a*strength;
    // Plain alpha masks use vertex red as the lighting mix only.
    float3 base=albedo.rgb*((vertexMode==3 || vertexMode==9)?float3(1,1,1):p.color.rgb);
    float3 lighting=illumination, emitted=0;
    float opacity=fade?lights[0].attenuation.x:1;
    float3 glint=0;
    if (vertexMode==7 || vertexMode==9) {
        float4 q=float4(ndc,1,1);
        float2 uv=float2(dot(q,ambient),dot(q,emissive))+specular.xy;
        float2 samplerMode=float2(fmod(specular.w,2),specular.w>=2);
        if (vertexMode==9) {
            // The stencil variant reserves s2 for opacity and shifts glint
            // to s3. Vertex RGB does not modulate its diffuse lighting.
            opacity=g_orm.Sample(g_samp,p.uv).g*p.color.a;
            glint=paintSample(g_emission,uv,samplerMode).rgb*specular.z;
        } else {
            glint=paintSample(g_orm,uv,samplerMode).rgb*specular.z;
            // Ordinary Glint modulates direct diffuse twice.
            lighting=p.propLight+(illumination-p.propLight)*base;
        }
        emitted=glint;
    } else if (vertexMode>=2) {
        float2 mask=g_orm.Sample(g_samp,p.uv).rg;
        float4 glow=lights[2].color;
        float emissionWeight=glow.a*(vertexMode==3?p.color.r:mask.r);
        emitted=glow.rgb*base*emissionWeight;
        lighting=lerp(lighting,glow.rgb*base,emissionWeight);
        if (vertexMode>=3) opacity=mask.g*p.color.a*lights[2].attenuation.x;
    }
    testOpacity(opacity);
    if (features&65536u) {
        float3 wn=float3(dot(n,lights[3].lightVector.xyz),dot(n,lights[3].color.xyz),dot(n,lights[3].attenuation.xyz));
        material.normal=wn;
        material.polish=albedo.a;
        material.emission=emitted;
        return float4(base,opacity);
    }
    float3 rgb=(base*lighting+spec)*shadow+glint;
    if (fade) rgb*=lights[2].attenuation.rgb;
    return float4(rgb,opacity);
}

float4 propLayer(PSIn p) {
    PropMaterial m;
    float4 pigment=propMaterial(p,m);
    if (!(features&65536u)) return pigment;
    float3 lit=worldSurface(p,m.normal,pigment.rgb,m.polish,m.metal,m.emission,false,ALL_LIGHTS,g_sun_dir.w)*m.cavity;
    if (vertexMode==1) lit*=lights[2].attenuation.rgb;
    return float4(lit,pigment.a);
}

// Legacy sphere coordinates use [-1,0] in V. Clamping a wrapped
// material to its first row loses the entire vertical reflection.
float3 sampleSphere(Texture2D map,float2 uv,float code) {
    if (code<100 || code>107) return map.Sample(g_clamp,uv).rgb;
    uint state=uint(code-100);
    if (state&4) {
        if (state&1) return (state&2)?map.Sample(g_pointClamp,uv).rgb:map.Sample(g_pointClampU,uv).rgb;
        return (state&2)?map.Sample(g_pointClampV,uv).rgb:map.Sample(g_pointWrap,uv).rgb;
    }
    if (state&1) return (state&2)?map.Sample(g_clamp,uv).rgb:map.Sample(g_clampU,uv).rgb;
    return (state&2)?map.Sample(g_clampV,uv).rgb:map.Sample(g_samp,uv).rgb;
}
static const uint FULL_MATERIAL=0, SINGLE_MAP=1, TWO_MAPS=2;
float4 shadeSurface(PSIn p, out float4 reflectionResponse, bool solidWorld, bool character, uint layout, uint lightingMode);

// Only for the World renderer's unmasked, unblended static materials.
// No opacity test or projection may discard a fragment on this path.
[earlydepthstencil]
float4 WorldOpaquePS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,ALL_LIGHTS);
}

// Common single-map scenery uses the same lighting, material height and
// tangent calculations but has no secondary pigment or environment layer.
[earlydepthstencil]
float4 WorldStaticPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,ALL_LIGHTS);
}

[earlydepthstencil]
float4 WorldKeyPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,KEY_ONLY);
}

[earlydepthstencil]
float4 WorldStaticKeyPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,KEY_ONLY);
}

[earlydepthstencil]
float4 WorldPointPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,POINT_LIGHTS);
}

[earlydepthstencil]
float4 WorldStaticPointPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,POINT_LIGHTS);
}

[earlydepthstencil]
float4 WorldKeyCrystalsPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,KEY_CRYSTALS);
}

[earlydepthstencil]
float4 WorldStaticKeyCrystalsPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,KEY_CRYSTALS);
}

[earlydepthstencil]
float4 WorldDayPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,DAY_ONLY);
}

[earlydepthstencil]
float4 WorldStaticDayPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,DAY_ONLY);
}

[earlydepthstencil]
float4 WorldPointOnlyPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,POINT_ONLY);
}

[earlydepthstencil]
float4 WorldStaticPointOnlyPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,POINT_ONLY);
}

[earlydepthstencil]
float4 WorldMixedPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,MIXED);
}

[earlydepthstencil]
float4 WorldStaticMixedPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,MIXED);
}

[earlydepthstencil]
float4 WorldWindowPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,WINDOW_LIGHTS);
}

[earlydepthstencil]
float4 WorldStaticWindowPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,WINDOW_LIGHTS);
}

// Colored tubes and sprays with arbitrary local lights, including crystals.
// Arc and socket receivers, windows and arena fire use the full program.
[earlydepthstencil]
float4 WorldTubesPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,FULL_MATERIAL,MIXED_TUBES);
}

[earlydepthstencil]
float4 WorldStaticTubesPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    return shadeSurface(p,reflectionResponse,true,false,SINGLE_MAP,MIXED_TUBES);
}

// Only standard dual-map scenery reaches these entries. Keep the same
// camera-specific light lists as the full material and single-map paths.
#define LAYERED_PS(entry, mode) \
    [earlydepthstencil] \
    float4 entry(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 { \
        return shadeSurface(p,reflectionResponse,true,false,TWO_MAPS,mode); \
    }
LAYERED_PS(WorldLayeredPS,ALL_LIGHTS)
LAYERED_PS(WorldLayeredKeyPS,KEY_ONLY)
LAYERED_PS(WorldLayeredPointPS,POINT_LIGHTS)
LAYERED_PS(WorldLayeredKeyCrystalsPS,KEY_CRYSTALS)
LAYERED_PS(WorldLayeredDayPS,DAY_ONLY)
LAYERED_PS(WorldLayeredPointOnlyPS,POINT_ONLY)
LAYERED_PS(WorldLayeredMixedPS,MIXED)
LAYERED_PS(WorldLayeredWindowPS,WINDOW_LIGHTS)
LAYERED_PS(WorldLayeredTubesPS,MIXED_TUBES)
#undef LAYERED_PS

// Unmasked actor programs 1 and 65 share shading with the general path.
// Keep actor shadow sampling out of the static opaque pipeline.
[earlydepthstencil]
float4 WorldActorPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    float4 shaded=shadeSurface(p,reflectionResponse,true,true,FULL_MATERIAL,ALL_LIGHTS);
    if (shaderFlags&64) {
        shaded.a*=saturate(1-p.propClip.x);
        // Ordinary reflection responses use only 0 and 3 in the two alpha bits.
        // Leave partially blended contact pixels at the original skin depth.
        if (p.propClip.y>.5 && shaded.a>.999) reflectionResponse.a=1./3.;
    }
    return shaded;
}

float4 interiorPigment(PSIn p, bool solid) {
    // Cutaway interior pigment follows the original screen projection.
    float4 uv=float4(p.propClip.xy/p.propClip.z,1,1);
    float2 generated=float2(dot(uv,sh[0]),dot(uv,sh[1]))*sh[2].x;
    float3 pigment;
    if (sh[7].z==5) {
        float2 offset=paintSample(g_normal,generated,sh[6].zw).xy;
        pigment=paintSample(g_albedo,offset+sh[5].x,sh[6].xy).rgb;
        if (!solid) testOpacity(sh[3].x);
    } else {
        pigment=paintSample(g_albedo,generated+sh[5].y,sh[6].xy).g*sh[3].rgb;
        if (!solid) testOpacity(sh[4].x);
    }
    [branch] if (solid && sceneKey.w>0) {
        // A thinned object's cut face retains its authored projection.
        // Shade the return at the lip with the same two colors as the set.
        float3 n=unitVector(p.world_nrm);
        float facing=abs(dot(n,unitVector(g_camera_pos.xyz-p.world_pos)));
        float lip=1-smoothstep(.04,.53,facing);
        float3 edge=lerp(sceneSky.rgb,sceneKey.rgb,saturate(.5+.5*n.y));
        pigment=pigment*(.65+.25*facing)+edge*lip*(.19+.29*lip)+.08*edge*sqrt(saturate(pigment));
    }
    return float4(pigment,1);
}

[earlydepthstencil]
float4 WorldInteriorPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    reflectionResponse=0;
    return interiorPigment(p,true);
}

float4 ScrollPS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    reflectionResponse=0;
    return scrollingLayer(p,shaderFlags>>27);
}

// Keep the particle permutations in a separate PSO. The multi-material
// shader's World lighting and visibility loops are unreachable on these draws.
float4 ParticlePS(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    reflectionResponse=0;
    if (shaderFlags&524288u) return maskedParticle(p,(shaderFlags>>28)|((shaderFlags>>17)&16u)|((shaderFlags>>15)&32u));
    // ParticleMode values are shared with render_ipc.hpp.
    uint mode=shaderFlags>>28;
    float4 texel=(shaderFlags & 134217728u)?g_albedo.Sample(g_clamp,p.uv):g_albedo.Sample(g_samp,p.uv);
    float4 layer=p.color*texel;
    if (mode==0) layer=float4(p.color.rgb*((shaderFlags & 33554432u)?4:1),p.color.a*texel.r);
    if (mode==14) {
        // The distortion field is oriented by screen derivatives of V.
        float t=p.color.a>0?saturate((texel.r-(1-p.color.a))/p.color.a):0;
        float2 slope=float2(-ddx(p.uv.y),ddy(p.uv.y));
        return float4(.5+.5*sh[3].x*slope,1,sh[2].x*t*t*(3-2*t));
    }
    if (mode==15) layer*=sh[2];
    if (mode==2) layer.a*=sh[2].a;
    if (mode==3 || mode==6) layer.rgb=p.pos.zzz;
    if (mode==4) {
        float3 tint=saturate(p.color.rgb*sh[2].rgb);
        layer.rgb=lerp(tint,1,saturate(2*texel.rgb-1));
        layer.a=saturate(layer.a*sh[2].a);
    }
    if (mode==5 || mode==6) layer.a=step(sh[2].x,layer.a);
    if (mode==7) {
        float t=saturate((layer.a-sh[2].x)*sh[3].x);
        layer.a=t*t*(3-2*t);
    }
    if (mode==10 || mode==11) layer=float4(sh[2].rgb+texel.r*sh[8].rgb,texel.r*p.color.a);
    if (mode==8 || mode==9) {
        float4 secondMap=sh[5].w>0?g_normal.Sample(g_clamp,p.uv2):g_normal.Sample(g_samp,p.uv2);
        if (shaderFlags & 2097152u) {
            float strength=texel.g*secondMap.g;
            float t=saturate((min(1,strength+diffuse.x)*p.color.a*diffuse.w-diffuse.z)*diffuse.y);
            return float4((sh[2].rgb+strength*sh[3].rgb)*p.color.rgb,t*t*(3-2*t));
        }
        float other=secondMap.r;
        layer=p.color*sh[2]*sh[3];
        layer.a*=texel.r*other;
    }
    if (mode==12) {
        float density=lerp(texel.r,texel.g,p.color.r);
        layer=float4(density*sh[2].rgb,texel.b>=p.color.g?p.color.b:0);
    }
    if (mode==13 || ((shaderFlags & 4194304u) && mode!=6)) {
        float4 other=sh[6].w>0?g_normal.Sample(g_clamp,p.uv2):g_normal.Sample(g_samp,p.uv2);
        if (mode==13) {
            float3 flame=lerp(saturate(other.rgb*sh[8].rgb*p.color.r),sh[8].rgb,p.color.r);
            float3 smoke=saturate(sh[2].rgb+p.color.b*emissive.rgb);
            layer.rgb=saturate(texel.rgb*smoke+flame);
            layer.a=saturate(texel.a*(p.color.a+other.a*p.color.g));
        } else layer.rgb*=other.rgb;
    }
    if (shaderFlags & 16777216u) {
        float2 xy=p.world_pos.xy/p.world_pos.z;
        float2 uv=xy*sh[5].xy*float2(1,-.5)+sh[5].zw;
        float sceneDepth;
        if (sh[6].z>0) {
            uint w,h; g_shadow.GetDimensions(w,h);
            sceneDepth=g_shadow.Load(int3(clamp(int2(uv*float2(w,h)),int2(0,0),int2(w-1,h-1)),0)).r;
        } else sceneDepth=g_shadow.SampleLevel(g_clamp,uv,0).r;
        float4 depthPoint=float4(xy,sceneDepth,1);
        float z=dot(depthPoint,sh[3])/dot(depthPoint,sh[4]);
        layer.a*=saturate((z-p.world_nrm.z)*.501);
    }
    return layer;
}

float4 PSMain(PSIn p, out float4 reflectionResponse : SV_Target1) : SV_Target0 {
    reflectionResponse=0;
    if (shaderFlags==256u) return float4(p.color.rgb,1);
    if (shaderFlags==258u) {
        // Distortion uses alpha and blue. Both images use the same warped UVs.
        float2 warp=g_orm.Sample(g_clamp,p.uv).ab*2-1;
        float2 uv=p.uv+sh[2].x*warp;
        float3 title=g_albedo.Sample(g_samp,uv).rgb*g_normal.Sample(g_samp,uv).g*(1-sh[0].y);
        float3 image=g_projection_mask.Sample(g_samp,uv).rgb*g_emission.Sample(g_samp,uv).g*sh[1].x;
        return float4(lerp(title,image,sh[0].x)*sh[0].w,1);
    }
    if ((shaderFlags&0x07ffffffu)==0x00400000u) return scrollingLayer(p,shaderFlags>>27);
    if (shaderFlags==524288u) {
        float2 dx=float2(sh[0].z,0),dy=float2(0,sh[0].w);
        float3 paint=paintSample(g_shadow,p.uv,sh[1].xy).rgb;
        float2 slope=float2(paintSample(g_shadow,p.uv-dx,sh[1].xy).b-paintSample(g_shadow,p.uv+dx,sh[1].xy).b,
                            paintSample(g_shadow,p.uv+dy,sh[1].xy).b-paintSample(g_shadow,p.uv-dy,sh[1].xy).b);
        float3 n=normalize(float3(4*paint.rg-2+clamp(5*slope,-.8,.8),1));
        float2 mapped=paintSample(g_normal,n.xy*float2(.5,-.5)+.5,sh[3].xy).rg;
        float4 env=paintSample(g_albedo,float2(mapped.x,1-mapped.y),sh[2].xy);
        return float4(env.rgb,env.a*saturate(20*paint.b));
    }
    if (shaderFlags & 0x10000000u) {
        uint mode=shaderFlags>>29;
        float mask=g_albedo.Sample(g_paintMask,p.uv).g*((shaderFlags&0x08000000u)?1:p.color.a);
        float alpha=mask;
        if (mode!=2 && mode!=5) {
            float4 q=p.world_pos.x*sh[0]+p.world_pos.y*sh[1]+p.world_pos.z*sh[2]+sh[3];
            float dist=1-g_normal.Sample(g_paintDetail,q.xy/q.w+.5).a-sh[4].x;
            float ramp=saturate(dist*sh[5].x);
            float away=dist>=0?saturate(abs(ramp-.4)*3.77358484):1;
            alpha=mask>.50195998?1-away:0;
            if (mode==6) return float4(sh[6].rgb+away*sh[7].rgb,mask>=.50195998?1-away:0);
            if (mode==3 || mode==4) return float4(sh[6].rgb+away*sh[7].rgb,alpha);
            if (mode==1) alpha=mask>.50195998?1-abs(sh[6].x-(dist>=0 && ramp>.4?1:0)):0;
        }
        return depthLayer(p.pos.z,alpha);
    }
    if (shaderFlags & 262144u) return emissiveLayer(p,shaderFlags>>19);
    if (shaderFlags & 32768u) {
        float4 normalMap=g_albedo.Sample(g_samp,p.uv);
        float3 n=lerp(float3(0,0,1),normalMap.xyz*2-1,sh[3].x);
        float3 basis=normalize(normalize(p.world_pos)*n.y+float3(0,n.x,0)+normalize(p.world_nrm)*n.z);
        float3 eye=normalize(float3(dot(sh[0].xyz,basis),dot(sh[1].xyz,basis),dot(sh[2].xyz,basis)));
        float4 env=g_normal.Sample(g_samp,eye.xy*float2(.5,-.5)+.5);
        if (shaderFlags & 1048576u) return env*float4(p.color.rgb,normalMap.a*p.color.a);
        float t=saturate((normalMap.a*p.color.a-sh[4].x)*sh[5].x);
        return env*float4(p.color.rgb,t*t*(3-2*t));
    }
    // Each sketch gets one opacity channel. The original pass blends
    // white with that opacity in the game's transparent draw order.
    if (shaderFlags & 16384u) {
        float3 view=normalize(g_camera_pos.xyz-p.world_pos);
        float rim=saturate(pow(abs(1-dot(normalize(p.world_nrm),view)),sh[0].x));
        return (rim*sh[1].x).xxxx;
    }
    // Named Gamebryo transition programs. sh[0..3] are the world-space
    // projector rows. The game's preshader has already folded progress and
    // the paint/thinner direction into the start, inverse width and colors.
    if (shaderFlags & (512u|1024u|2048u|8192u)) {
        float4 q = p.world_pos.x*sh[0]+p.world_pos.y*sh[1]+p.world_pos.z*sh[2]+sh[3];
        float2 uv=q.xy/q.w + 0.5;
        float distance=1.0-g_albedo.Sample(g_paintMask,uv).a-sh[4].x;
        float ramp=distance<0?0:saturate(distance*sh[5].x);
        if (shaderFlags & 512u) {
            float edge=distance<0 ? 1 : saturate(abs(ramp-0.4)/0.265);
            return float4(sh[6].rgb+edge*sh[7].rgb,1-edge);
        }
        float side=abs(sh[6].x-(ramp>0.4 ? 1.0 : 0.0));
        if (shaderFlags & 8192u) {
            float2 a=g_normal.Sample(g_paintDetail,p.uv+sh[8].xy).ra;
            float2 b=g_normal.Sample(g_paintDetail,(p.uv+sh[8].zw)*0.5).ra;
            // Retail dp2add uses two replicated scalar inputs and zero bias.
            return float4((a+b)*0.5,1,2*side*sh[7].x*sh[7].y);
        }
        if (shaderFlags & 2048u) return float4(1,1,1,1-side);
        float3 view=normalize(g_camera_pos.xyz-p.world_pos);
        float fresnel=saturate(pow(abs(1-dot(normalize(p.world_nrm),view)),sh[7].x));
        return float4(1,1,1,side*fresnel*sh[8].x);
    }
    projectedCutout(p);
    if ((shaderFlags&4) && (sh[7].z==5 || sh[7].z==6)) {
        return interiorPigment(p,false);
    }
    if ((shaderFlags & ~4224u)==0x110000u) return propLayer(p);
    return shadeSurface(p,reflectionResponse,false,g_material_kind==7,FULL_MATERIAL,ALL_LIGHTS);
}

float4 shadeSurface(PSIn p, out float4 reflectionResponse, bool solidWorld, bool character, uint layout, uint lightingMode) {
    // The renderer selects the two compact layouts only for ordinary
    // finishes. Leave both layers, the optional blend mask and the emissive
    // vein intact. The latter can lose its textures after PSO selection.
    float finish=layout==FULL_MATERIAL?g_sun_dir.w:0;
    uint flags=layout==SINGLE_MAP?0x104u:layout==TWO_MAPS?(0x10cu|(shaderFlags&0x30u)):
               character && solidWorld?1u:shaderFlags;
    float variant=layout==SINGLE_MAP?0:layout==TWO_MAPS?(sh[7].z==11?11:0):sh[7].z;
    const bool marquee=flags==0x104 && variant==13;
    if (marquee) {
        float3 uv=float3(p.uv,1);
        p.uv=float2(dot(uv,sh[5].xyz),dot(uv,sh[6].xyz));
    }
    reflectionResponse=0;
    float cavity=1;
    bool modelBasis=_pad0.y && dot(p.propTangent,p.propTangent)>1e-9;
    if (modelBasis) staticFrame(unitVector(p.world_nrm),p.propTangent,p.propBitangent);
    // Keep the marquee's narrow painted sockets registered to the bulb mask
    // when the camera moves. Bright lenses aren't recesses in the metal.
    if (!marquee && !(character && solidWorld) && _pad1.x>0 && (!_pad0.y || modelBasis)) {
        float3 N=unitVector(p.world_nrm);
        float3 V=unitVector(g_camera_pos.xyz-p.world_pos);
        // The outer test guarantees that a supplied basis is valid. Only
        // draws without one need the derivative frame. The flag is uniform.
        float3 T=p.propTangent,B=p.propBitangent;
        [branch] if (!_pad0.y) {
            float3 a=cross(ddy(p.world_pos),N),b=cross(N,ddx(p.world_pos));
            float2 u=ddx(p.uv),v=ddy(p.uv);
            float handed=sign(dot(a,ddx(p.world_pos)));
            T=unitVector(a*u.x+b*v.x)*handed;
            B=unitVector(a*u.y+b*v.y)*handed;
        }
        cavity=reliefUV(p.uv,float3(dot(V,T),dot(V,B),dot(V,N)));
    }
    bool detail=(flags&4) && variant==1;
    bool floorSheen=(flags&4) && (variant==8 || variant==9);
    bool floorLights=floorSheen && sh[7].w==1;
    bool metalSheen=floorSheen || ((flags&4) && variant==2);
    // Share one mask across pigment, normals and emission. Take derivatives
    // before the visibility branch so edge pixels retain the same footprint.
    float mixLayer=(flags&8)?layerMix(p):1;
    float4 base=closeColor(g_sourceColor,p.uv,g_albedo.Sample(g_samp,p.uv),131072u,mixLayer!=0);
    if (flags&8) {
        float4 second=closeColor(g_normal,p.uv2,g_normal.Sample(g_samp,p.uv2),262144u,mixLayer!=1);
        base=lerp(second,base,mixLayer);
    }
    if (detail) {
        float3 detailColor=g_orm.Sample(g_samp,p.uv2).rgb;
        base.rgb=saturate(base.rgb*lerp(1,2*detailColor,p.color.a));
    }
    if (flags & 2) return float4(p.color.rgb,p.color.a*base.r);
    float4 tint = vertexMode==2 ? p.color : diffuse;
    float3 emit = vertexMode==1 ? p.color.rgb : emissive.rgb;
    base.a *= tint.a;
    if (!solidWorld) {
        if ((flags&4) && variant==4) stencilOpacity(p);
        else testOpacity(base.a);
    }
    float3 N = dot(p.world_nrm, p.world_nrm) > 1e-6 ? normalize(p.world_nrm) : float3(0.0, 1.0, 0.0);
    // Strict unit-normal check so non-normal stage-1 masks/lightmaps never corrupt shading.
    float3 n_ts = g_normal.Sample(g_samp, p.uv).xyz * 2.0 - 1.0;
    if (detail) {
        float3 detailNormal=g_emission.Sample(g_samp,p.uv2).xyz*2-1;
        if (_pad0.y>1.5) {
            float2 axis=p.propLight.xy;
            float len2=dot(axis,axis);
            if (len2>.0001 && abs(p.propLight.z)>.5) {
                axis*=rsqrt(len2);
                detailNormal.xy=axis*detailNormal.x+float2(-axis.y,axis.x)*(sign(p.propLight.z)*detailNormal.y);
            } else detailNormal=float3(0,0,1);
        }
        n_ts=unitVector(n_ts+p.color.a*(detailNormal-float3(0,0,1)));
    }
    float n_ts_len = length(n_ts);
    bool authoredWorld=modelBasis && (features&65536u);
    float facing=authoredWorld?smoothstep(0,.10,n_ts.z):smoothstep(.55,.75,n_ts.z);
    float confidence=(1-smoothstep(.09,.22,abs(n_ts_len-1)))*facing;
    if (character) {
        // Use the skinned basis before interpolation. Screen-space
        // derivatives are constant per triangle and break curved cheeks.
        // Interpolating independently on curved faces can tip the tangent
        // back into N. Preserve the signed binormal from the vertex stage.
        float3 B=cross(p.propTangent,N);
        if (dot(B,B)>.000001) {
            // Opposite tangent signs can share a triangle. Fade out the
            // ambiguous axis through zero instead of flipping a unit vector.
            B*=rsqrt(max(.04,dot(B,B)));
            float hand=clamp(4*dot(B,p.propBitangent),-1,1);
            N=unitVector(N*n_ts.z+cross(N,B)*n_ts.x+B*(hand*n_ts.y));
        }
    } else if ((features&65536u) && (flags&12)==12 && !(flags&32) && sh[7].x==1) {
        float2 uvB=sh[7].y?p.uv2:p.uv;
        float3 dx=ddx(p.world_pos),dy=ddy(p.world_pos);
        float3 a=layerNormal(g_emission.Sample(g_samp,p.uv).xyz*2-1,N,dx,dy,p.uv,p,modelBasis);
        if (_pad0.y>1.5) {
            p.propTangent=p.propLight;
            p.propBitangent=p.propEye;
            modelBasis=dot(p.propLight,p.propLight)>1e-9;
            if (modelBasis) staticFrame(N,p.propTangent,p.propBitangent);
        }
        float3 b=layerNormal(g_material_field.Sample(g_samp,uvB).xyz*2-1,N,dx,dy,uvB,p,modelBasis);
        N=unitVector(lerp(b,a,mixLayer));
    } else if (modelBasis && !(flags&8)) {
        float3 slope=p.propTangent*n_ts.x+p.propBitangent*n_ts.y;
        float boost=1+.42*g_camera_pos.w;
        // Bound the tilt on compressed near-horizontal samples, including
        // places where the interpolated tangent cancels across a seam.
        float up=authoredWorld?max(.32,n_ts.z):n_ts.z;
        N=unitVector(lerp(N,unitVector(N*up+slope*boost),confidence));
    } else if (!_pad0.y && !(flags&8)) {
        float3 dp1 = ddx(p.world_pos);
        float3 dp2 = ddy(p.world_pos);
        float2 duv1 = ddx(p.uv);
        float2 duv2 = ddy(p.uv);
        float3 dp2perp = cross(dp2, N);
        float3 dp1perp = cross(N, dp1);
        float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
        float invmax = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-6));
        float3 perturbed = normalize(T * (invmax * n_ts.x) + B * (invmax * n_ts.y) + N * n_ts.z);
        if (dot(perturbed, perturbed) > 0.5) {
            if (_pad1.x>0) {
                float side=sign(dot(dp1,dp2perp));
                float3 initial=unitVector(lerp(N,perturbed,.55*confidence));
                float3 enhanced=unitVector((unitVector(T)*n_ts.x+unitVector(B)*n_ts.y)*side*1.42+N*max(.24,n_ts.z));
                N=unitVector(lerp(initial,unitVector(lerp(N,enhanced,confidence)),g_camera_pos.w));
            } else N = normalize(lerp(N, perturbed, 0.55*confidence));
        }
    }
    float3 V = normalize(g_camera_pos.xyz - p.world_pos);
    if (floorLights) V=unitVector(mul(float4(p.propEye,0),g_world).xyz);
    float4 shadows = (!(features&65536u) && (flags&128)) ? g_shadow.SampleLevel(g_samp,p.pos.xy*g_sun_dir.xy,0) : 0;
    float4 specMap=g_orm.Sample(g_samp,p.uv);
    float gloss = specMap.g;
    float3 sheen=0;
    const bool maskedEnv=(flags&4) && variant==3;
    const bool envEmissive=(flags&4) && variant==7;
    float emissionMix=0;
    float3 lamp=0;
    if (maskedEnv || envEmissive) {
        float2 n=float2(dot(N,sh[4].xyz),dot(N,sh[5].xyz));
        float3 env=sampleSphere(g_orm,(1+n)*float2(.5,-.5),sh[6].w);
        float3 mask=g_emission.Sample(g_samp,p.uv).rgb;
        if (envEmissive) {
            emissionMix=mask.g;
            lamp=env+sh[6].rgb;
        } else sheen=env*sh[6].rgb*mask;
    }
    if (metalSheen) {
        float2 eyeNormal=float2(dot(N,sh[4].xyz),dot(N,sh[5].xyz));
        float2 sheenUV=(1+eyeNormal)*float2(.5,-.5);
        // Floor maps use the reflected surface-to-eye vector in object XZ.
        // Normalizing after transposing the NiTransform cancels uniform scale.
        if (floorSheen) sheenUV=.5+.5*unitVector(mul((float3x3)g_world,reflect(V,N))).xz;
        sheen=sampleSphere(g_emission,sheenUV,floorLights?sh[6].y:sh[6].w)*specMap.rgb;
        base.rgb*=sh[6].x;
    }
    if (solidWorld || (features&65536u)) {
        float3 pigment=base.rgb;
        if (flags&4) pigment*=lerp(.80,1.12,saturate(2*p.color.rgb));
        else if (!(flags&1)) pigment*=tint.rgb;
        float3 emitted=(flags&5)?0:base.rgb*emit;
        // The Cheshire exit has its own animated bulb mask. Keep the dark
        // metal between bulbs in the same light as the painted face. The
        // gradient runs vertically along the first column of the ramp.
        [branch] if (marquee) {
            float2 scroll=(p.uv+sh[4].xy)*sh[4].z;
            float intensity=g_projection_mask.Sample(g_samp,scroll).r;
            float3 ramp=g_emission.SampleLevel(g_clamp,float2(0,intensity),0).rgb;
            float bulb=saturate(specMap.g);
            float energy=dot(ramp,float3(.24,.64,.12));
            float3 enamel=lerp(ramp,energy.xxx,.10);
            pigment*=1-.65*bulb;
            emitted=bulb*(.10*base.rgb+enamel*1.8);
        }
        if (flags&131072u)
            emitted+=g_emission.Sample(g_samp,p.uv*sh[4].z+sh[4].xy).rgb*(gloss*p.color.a);
        // The demon relief has a separate animated furnace map. Its
        // painted cavities carry the original mask, including closed lids.
        if (finish==6 && flags==0x20104) {
            float ember=smoothstep(.05,.55,emitted.r)*saturate(3*(emitted.r-emitted.b));
            emitted+=ember*float3(2.4,.62,.05);
        }
        float polish=marquee?lerp(.24,.48,specMap.g):(flags&256)?base.a*saturate(sh[3].x):gloss;
        float metallic=0;
        if (metalSheen) {
            metallic=saturate(max(specMap.r,max(specMap.g,specMap.b)));
            polish=lerp(.19,.92,saturate(specMap.a))*sqrt(metallic);
            // The static light stream is encoded at half intensity.
            // Preserve authored overbright regions on metal, including
            // lenses sharing their material with the darker housing.
            float3 bright=saturate(2*p.color.rgb-1);
            emitted+=.55*sheen*sheen+bright*bright*(3.2*base.rgb+sheen);
            pigment=lerp(pigment,max(pigment,specMap.rgb),.55*metallic);
        }
        if (maskedEnv) {
            emitted+=.35*sheen*sheen;
            polish=lerp(polish,.86,saturate(max(sheen.r,max(sheen.g,sheen.b))));
        }
        [branch] if (flags==0x11c && variant==11) {
            // Both UV charts use the same blend as the normal and albedo.
            // Keep rock lit across the join. Only the embedded facets glow.
            float3 a=veinMaskA.Sample(g_samp,p.uv).rgb;
            float3 b=veinMaskB.Sample(g_samp,p.uv2).rgb;
            float3 gem=veinColor.Sample(g_samp,p.uv).rgb;
            float3 weight=saturate(lerp(b,a,mixLayer));
            float edge=fifth(1-saturate(abs(dot(V,N))));
            emitted+=weight*pow(saturate(gem),2.2)*(3.9+1.5*edge);
            polish=lerp(polish,.86,max(weight.r,max(weight.g,weight.b)));
        }
        if (character) polish=lerp(.12,.72,saturate(gloss));
        if (character && finish==7) {
            // The ink shares an atlas with costumes and teeth. Leave the
            // accessories matte. Keep the artist's warm facial markings.
            float ink=smoothstep(.012,.13,base.b-base.g)*(1-smoothstep(.46,.79,base.g));
            float eyes=smoothstep(.54,.92,base.r)*smoothstep(.21,.68,base.g-base.b);
            polish=lerp(polish,.82,ink);
            pigment=lerp(pigment,pigment*float3(.71,.63,.95),ink);
            float3 coat=reflect(-V,N);
            float3 sky=lerp(sceneSky.rgb,sceneKey.rgb,saturate(.5+.5*coat.y));
            emitted+=ink*sky*(.035+.18*fifth(1-saturate(abs(dot(N,V)))))+
                eyes*base.rgb*float3(.92,.63,.18);
        }
        if (character && finish==8) {
            metallic=smoothstep(.23,.68,gloss)*.68;
            polish=lerp(.27,.89,saturate(gloss));
        }
        if (finish==9) {
            // The hanging costumes are cloth, including their dark folds.
            metallic=0;
            polish=.12+.14*saturate(gloss);
        } else if (finish==10) {
            // Let the painted panels stay matte around polished fittings.
            float trim=smoothstep(.28,.78,gloss);
            metallic=.15+.62*trim;
            polish=lerp(.32,.9,trim);
            emitted+=.045*trim*sceneKey.rgb*fifth(1-saturate(dot(N,V)));
        } else if (finish==11) {
            // Preserve the face paint and separate the light coat from dark seams.
            float coat=smoothstep(.37,.82,dot(base.rgb,float3(.26,.62,.12)));
            metallic=0;
            polish=lerp(.35,.14,coat);
            emitted+=base.rgb*coat*sceneSky.rgb*(.025+.10*fifth(1-saturate(dot(N,V))));
        }
        if (finish==2) emitted+=base.rgb*float3(1.65,.68,.12)*smoothstep(.48,.81,base.r);
        // Only opt in surfaces with a valid projected reflection receiver.
        // Filter out walls, rough grout, fabric and character silhouettes
        // before launching any screen-space rays.
        float response=smoothstep(.62,.95,N.y)*smoothstep(.08,.74,polish)*cavity;
        if (finish==1 || finish==9 || finish==11 || character) response=0;
        // Positive-Y receivers only. Keep a representable zero for both
        // lateral components so a level floor reflects straight ahead.
        reflectionResponse=(worldEye.w>0 && response>0)
            ? float4(saturate(response),(N.xz*511+512)/1023,1) : 0;
        float3 color=worldSurface(p,N,pigment,polish,metallic,emitted,character,lightingMode,finish)*cavity;
        // Reserve the top of the display curve for the lit parts of the
        // animated strip. Use filtered coverage even on distant bulbs.
        if (marquee) color+=(1-color)*(.78*saturate(emitted*.66));
        if ((flags&4) && variant==12 && !g_sun_dir.z) {
            // Painted pipe channels. Preserve the painted markings through
            // the light pass without flattening the rest of the housing.
            color=lerp(color,base.rgb*sh[6].rgb,specMap.rgb);
        }
        if ((flags&4) && variant==10) {
            color=lerp(sh[6].rgb,color,p.color.a);
            reflectionResponse.x*=p.color.a;
        }
        // Character ink is a second optical layer. The game's animation
        // provides both the reveal threshold and the refractive phase.
        [branch] if (character && g_sun_dir.z==0 && sh[0].w==1) {
            float mask=g_emission.Sample(g_samp,float2(p.uv.x,1-p.uv.y)).g;
            float dist=mask-sh[0].x;
            float width=clamp(.65*fwidth(mask),.002,.04);
            float coat=smoothstep(-width,width,dist);
            float2 axis=float2(dot(N,sh[1].xyz),dot(N,sh[2].xyz));
            float3 chrome=sampleSphere(g_projection_mask,(axis+1)*float2(.5,-.5),sh[6].w);
            float rim=fifth(1-saturate(dot(V,N)));
            float3 silver=chrome*(.62+.42*color)+.26*color+rim*float3(.23,.32,.43);
            float wet=(1-smoothstep(width,width+.022,abs(dist)))*smoothstep(0,.04,min(mask,1-mask));
            if (sceneKey.w>0) {
                float band=dot(axis,float2(.91,.41));
                float strip=1-smoothstep(.018,.079+fwidth(band),abs(band-.42));
                float3 edge=lerp(sceneSky.rgb,sceneKey.rgb,saturate(.5+.5*axis.y));
                silver=silver*(.71+.26*edge)+edge*(.18*rim+.27*strip);
                silver+=wet*float3(.19,.25,.29);
            }
            color=lerp(color,silver,coat)+wet*float3(.36,.45,.52);
        }
        [branch] if (character && g_sun_dir.z==0 && sh[0].w==2 && sh[0].x>0) {
            float amount=saturate(sh[0].x);
            float3 surface=unitVector(p.world_nrm);
            float3 clipN=mul(float4(surface,0),worldClip).xyz;
            float2 bend=clipN.xy*float2(.5,-.5)*sh[0].y*amount;
            float2 uv=p.pos.xy*g_sun_dir.xy;
            float4 behind=g_projection_mask.SampleLevel(g_clamp,uv+bend,0);
            float4 center=g_projection_mask.SampleLevel(g_clamp,uv,0);
            float3 transmitted=lerp(center.rgb,behind.rgb,behind.a);
            float rim=pow(saturate(1-dot(surface,V)),.75);
            float3 film=lerp(transmitted,rim*float3(.30,.60,1),rim);
            if (sceneKey.w>0) {
                float3 thinColor=lerp(sceneSky.rgb,float3(.35,.9,1),.48);
                float turn=1-saturate(dot(surface,V));
                float inkLine=1-smoothstep(.018,.061+fwidth(turn),abs(turn-.61));
                film=transmitted*lerp(1,.45+.40*thinColor,rim)
                    +thinColor*rim*rim*.55+inkLine*float3(.21,.31,.33);
            }
            float edge=4*amount*(1-amount);
            color=lerp(color,film,amount)+edge*rim*float3(.09,.18,.23);
        }
        [branch] if ((finish==3 || finish==4) && g_sun_dir.z==0) {
            // Light enters along the painted growth lines. Split the broad
            // internal transmission and the sharp facets at the interface.
            float t=.5+.5*sin(dot(p.world_pos,float3(.47,.13,.29)));
            t=t*t*(3-2*t);
            float3 hue=finish==4?float3(1,.36,.026):lerp(float3(.055,.48,1),float3(1,.035,.52),t);
            float density=dot(base.rgb,float3(.24,.58,.18));
            // Project the refracted ray into the artist's tangent frame.
            // A second layer of striations moves behind the surface.
            float3 through=refract(-V,N,.64);
            float2 parallax=float2(dot(through,unitVector(p.propTangent)),dot(through,unitVector(p.propBitangent)));
            float3 inner=g_albedo.Sample(g_samp,p.uv+.065*parallax).rgb;
            float veins=saturate(.5+3.2*dot(inner-base.rgb,float3(.24,.58,.18)));
            float path=saturate(.60*density+.46*emissionMix+.34*saturate(N.y)+.21*(veins-.5));
            float3 reflected=reflect(-V,N);
            float fresnel=fifth(1-saturate(abs(dot(N,V))));
            float glint=pow(saturate(dot(reflected,unitVector(float3(.45,.8,-.3)))),42);
            float3 inside=pow(hue,1.35)*(.10+.70*path)+sqrt(hue)*path*path*.84;
            float3 facet=inside+.32*color+(.38*fresnel+.95*glint+.82*smoothstep(.42,.93,path))*lerp(sqrt(hue),1,.78);
            float peak=max(facet.r,max(facet.g,facet.b));
            return float4(facet/(1+max(0,peak-.88)*.92),1);
        }
        return float4(lerp(color,lamp,emissionMix),1);
    }
    float3 lit = lightCount ? 0 : tint.rgb;
    if (shaderFlags & 4) { lit=max(2*p.color.rgb,sh[0].rgb); emit=0; }
    if (shaderFlags & 1) {
        float x=N.x, y=N.y, z=N.z;
        float3 irradiance = sh[0].rgb + 0.4886025*(y*sh[1].rgb+z*sh[2].rgb+x*sh[3].rgb)
            + 1.0925485*(x*y*sh[4].rgb-y*z*sh[5].rgb-x*z*sh[7].rgb)
            + (0.9461747*z*z-0.31539157)*sh[6].rgb + 0.5462742*(x*x-y*y)*sh[8].rgb;
        lit = 2*saturate(irradiance/255);
        float4 rim=lights[3].color;
        float edge=pow(saturate(1-dot(N,V)),max(rim.x,0.001));
        float shininess=max(gloss*lights[0].attenuation.x,0.001);
        float3 H=normalize(V+lights[3].attenuation.xyz);
        float spec=pow(max(dot(N,H),0.001),shininess)*lights[1].attenuation.x;
        float3 result=base.rgb*lit + edge*lit*gloss*rim.y;
        return float4(result+spec*lights[3].lightVector.rgb*gloss,1);
    }
    float3 highlight = 0;
    float3 wrappedLight=0;

    if (floorLights) {
        // SM3 compares the world point delta directly with the local normal.
        // The spot half vectors instead use local positions from the PS bank.
        float3 n=unitVector(mul((float3x3)g_world,N));
        float3 eye=unitVector(p.propEye);
        float3 energy=0, shine=0;
        float exponent=max(.001,sh[2].x*specMap.a);
        [unroll] for (uint k=0;k<4;++k) if (k<lightCount) {
            float3 l,radiance;
            if (k==0) {
                l=unitVector(p.propPoint.xyz);
                radiance=p.propPoint.w*float3(lights[3].lightVector.w,lights[3].color.w,lights[3].attenuation.w);
            } else {
                PropSpot spot=spots[k-1];
                l=unitVector(spot.local.xyz-(sh[4].xyz-p.propEye));
                radiance=spot.color.rgb*p.propSpot[k-1]*(dot(spot.shadow.xyz,shadows.rgb)+spot.shadow.w);
            }
            energy+=radiance*saturate(dot(n,l));
            shine+=radiance*pow(clamp(dot(n,unitVector(l+eye)),.001,1),exponent);
        }
        lit=max(2*p.color.rgb+energy,sh[0].rgb);
        float rim=pow(abs(1-dot(n,eye)),max(.001,sh[5].x))*sh[5].y;
        highlight=shine*(1+rim)*sh[3].x*specMap.rgb;
    }
    for (uint i=0; i<min(lightCount,4u) && !(shaderFlags & 1) && !floorSheen; ++i) {
        SceneLight src = lights[i];
        if (src.lightVector.w==1) {
            lit += src.color.rgb * (vertexMode==2 ? tint.rgb : ambient.rgb);
            continue;
        }
        bool directional = src.lightVector.w==3;
        float3 delta = src.lightVector.xyz - (directional ? 0 : p.world_pos);
        float d = max(length(delta),0.0001);
        float3 L = delta/d;
        float atten = directional ? 1 : rcp(max(dot(src.attenuation.xyz,float3(1,d,d*d)),0.0001));
        float3 radiance = src.color.rgb*atten;
        float nl=dot(N,L);
        lit += tint.rgb*radiance*saturate(nl);
        // Add a warm penumbra only where light grazes the surface.
        if (features&4096) {
            float wrap=saturate((nl+.35)/1.35)-saturate(nl);
            wrappedLight+=radiance*wrap*float3(.62,.41,.28);
        }
        highlight += radiance*specular.rgb*gloss*pow(saturate(dot(N,normalize(L+V))),max(specular.w,1));
    }
    if (shaderFlags & 256) {
        float3 direction=normalize(mul(float4(sh[1].xyz,0),g_world).xyz);
        float ndh=max(dot(N,normalize(V+direction)),0.001);
        float glossiness=max((metalSheen?specMap.a:base.a)*sh[2].x,0.001);
        highlight+=saturate(2*p.color.rgb)*pow(ndh,glossiness)*(metalSheen?specMap.rgb:base.aaa)*sh[3].x;
    }
    float3 pigmentLight=base.rgb*(lit+emit);
    if (floorSheen && sh[7].z==9) pigmentLight=max(base.rgb*(2*p.color.rgb),sh[0].rgb);
    float3 rgb=pigmentLight+highlight+sheen;
    if (shaderFlags&131072u) {
        // EmissMask_DL applies the green mask and tinted vertex alpha before shadows.
        float2 uv=p.uv*sh[4].z+sh[4].xy;
        rgb+=g_emission.Sample(g_samp,uv).rgb*(gloss*p.color.a);
    }
    if ((flags&4) && variant==10) rgb=lerp(sh[6].rgb,rgb,p.color.a);
    if (shaderFlags&4) rgb *= 1-0.6*shadows.a;
    if (envEmissive) rgb=lerp(rgb,lamp,emissionMix);
    if (features&4096) rgb+=base.rgb*wrappedLight*(1-saturate(rgb));
    if (features&8192) {
        // Y is the vertical axis of the XZ wave planes. Reduce the fill
        // where baked or dynamic light already brings the surface to white.
        float3 sky=float3(.047,.069,.102),ground=float3(.081,.048,.028);
        float3 fill=lerp(ground,sky,saturate(.5+.5*N.y));
        rgb+=base.rgb*fill*(1-saturate(rgb))*(1-.55*shadows.a);
    }
    if (features&4) {
        float fresnel=pow(1-saturate(abs(dot(N,V))),3);
        rgb+=float3(.16,.22,.32)*fresnel*(1-saturate(rgb));
    }
    if (features&8) {
        // Narrow enamel highlights from real point and directional lights.
        [loop] for(uint li=0;li<min(lightCount,4u);++li) {
            SceneLight light=lights[li];
            if (light.lightVector.w<=1) continue;
            float3 L=light.lightVector.xyz-(light.lightVector.w==3?0:p.world_pos);
            float d=max(length(L),.001);
            float attenuation=light.lightVector.w==3?1:rcp(max(1,dot(light.attenuation.xyz,float3(1,d,d*d))));
            float3 halfVec=V+L/d;
            float spec=pow(saturate(dot(N,halfVec/max(.001,length(halfVec)))),36);
            rgb+=.28*light.color.rgb*attenuation*spec*saturate(dot(N,L/d));
        }
    }
    if (features&3) rgb=atmosphere(rgb,p.world_pos);
    return float4(rgb,1); // Coverage for the opaque handoff.
}

struct SkyPSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

SkyPSIn SkyVSMain(uint vid : SV_VertexID) {
    SkyPSIn o;
    float2 p = float2((vid == 2) ? 3.0 : -1.0, (vid == 1) ? 3.0 : -1.0);
    o.pos = float4(p, 0.9999, 1.0);
    o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    return o;
}

// For each 4x4 codec boundary, predict its step from the two interior
// slopes. Limit the correction to discontinuities in otherwise quiet paint.
// Work symmetrically so a pair of boundary texels keeps the same mean.
float3 blockStep(float3 a,float3 b,float3 c,float3 d) {
    float3 step=c-b;
    float3 residual=step-.5*((b-a)+(d-c));
    float local=max(dot(b-a,b-a),dot(d-c,d-c));
    float gate=(1-smoothstep(.002,.016,dot(step,step)))*
               (1-smoothstep(.001,.008,local));
    return clamp(residual,-abs(step),abs(step))*(.44*gate);
}
float3 repairBlock(float2 pos,float2 size,float2 axis) {
    float2 q=floor(pos+.5);
    float u=dot(q,axis);
    float side=u-4*floor(u*.25);
    if (side==1 || side==2 || u==0 || u==dot(size,axis)-1) return 0;
    float2 left=q-(side==0?axis:0);
    float2 uv=(left+.5)/size;
    float2 delta=axis/size;
    float3 fix=blockStep(g_normal.SampleLevel(g_clamp,uv-delta,0).rgb,
                         g_normal.SampleLevel(g_clamp,uv,0).rgb,
                         g_normal.SampleLevel(g_clamp,uv+delta,0).rgb,
                         g_normal.SampleLevel(g_clamp,uv+2*delta,0).rgb);
    float d=dot(pos-left,axis)-.5;
    return fix*(-sign(d)*saturate(2*abs(d))*saturate(1.5-abs(d)));
}
float4 reconstructAlbedo(SkyPSIn p,bool compressed) {
    uint w,h;
    g_normal.GetDimensions(w,h);
    float2 size=float2(w,h);
    float footprint=max(abs(ddx(p.uv.x))*size.x,abs(ddy(p.uv.y))*size.y);
    float2 pos=p.uv*size-.5;
    float3 repair=0;
    if (compressed && footprint<1.25)
        repair=repairBlock(pos,size,float2(1,0))+repairBlock(pos,size,float2(0,1));
    float lod=round(log2(footprint));
    float4 original=g_normal.SampleLevel(g_clamp,p.uv,lod);
    // Retain brush detail when the camera pulls back to an authored mip.
    // Leave quiet compression seams and the distant mip tail alone.
    float2 d=exp2(lod)/size;
    float3 low=.25*(g_normal.SampleLevel(g_clamp,p.uv+float2(d.x,0),lod).rgb+
                    g_normal.SampleLevel(g_clamp,p.uv-float2(d.x,0),lod).rgb+
                    g_normal.SampleLevel(g_clamp,p.uv+float2(0,d.y),lod).rgb+
                    g_normal.SampleLevel(g_clamp,p.uv-float2(0,d.y),lod).rgb);
    float3 band=original.rgb+repair-low;
    float power=dot(band,band);
    float boost=.42*smoothstep(.00015,.002,power)*rsqrt(1+60*power)*saturate(1-lod*.25);
    return float4(saturate(original.rgb+repair+band*boost),original.a);
}

float4 FilterAlbedoPS(SkyPSIn p):SV_TARGET {return reconstructAlbedo(p,false);}
float4 RepairAlbedoPS(SkyPSIn p):SV_TARGET {return reconstructAlbedo(p,true);}

// Estimate height relative to a local reference plane. Integrate -dH/dUV
// along opposing rays so a constant tangent tilt contributes no relief.
float2 normalSlope(float2 uv) {
    float3 n=2*g_normal.SampleLevel(g_samp,uv,0).xyz-1;
    return clamp(n.xy/max(n.z,.38),-1.5,1.5)*smoothstep(.16,.59,n.z);
}
float IntegrateHeightPS(SkyPSIn p):SV_TARGET {
    float2 dx=abs(ddx(p.uv)),dy=abs(ddy(p.uv));
    float h=0;
    [unroll] for (int i=0;i<6;++i) {
        float r=.6+i*(.72+.19*i);
        float x=normalSlope(p.uv+r*dx).x-normalSlope(p.uv-r*dx).x;
        float y=normalSlope(p.uv+r*dy).y-normalSlope(p.uv-r*dy).y;
        h+=(x+y)*(.26-.026*i);
    }
    return saturate(.5+.48*h);
}

float4 SkyPSMain(SkyPSIn p) : SV_TARGET {
    // Wasteland twilight vertical gradient: deep indigo zenith -> dusty violet -> warm misty horizon.
    float t = saturate(p.uv.y);
    float3 zenith  = float3(0.032, 0.048, 0.115);
    float3 mid     = float3(0.110, 0.135, 0.245);
    float3 horizon = float3(0.240, 0.205, 0.275);
    float3 col = (t < 0.55) ? lerp(zenith, mid, t / 0.55) : lerp(mid, horizon, (t - 0.55) / 0.45);
    // Subtle soft sun-side atmospheric glow
    float2 g = (p.uv - float2(0.72, 0.42)) * float2(1.4, 2.2);
    col += float3(0.22, 0.17, 0.28) * exp(-dot(g, g) * 2.5);
    float3 out_c = pow(max(ACESFilm(col), 0.0), 1.0 / 2.2);
    return float4(out_c, 1.0);
}

// Opaque-only postprocessing. Depth is the helper's D32 pre-composite
// depth. Uncovered pixels are reserved for the rest of Gamebryo's frame.
Texture2D g_pp_src0 : register(t0);
Texture2D g_pp_src1 : register(t1);
Texture2D<float> g_pp_depth : register(t2);
Texture2D<float4> g_pp_response : register(t3);

// Test all blurred texels once per 48x48 tile. The maximum offsets
// in the lens and star kernels then require at most a 2x2 block lookup.
// Radial shafts can reach across the image and use their existing feature flag.
RWTexture2D<uint> glowActivity : register(u6);
Texture2D<uint> glowMask : register(t4);
groupshared uint glowPresent;
[numthreads(16,16,1)]
void BloomTilesCS(uint3 group:SV_GroupID,uint3 tid:SV_GroupThreadID,uint i:SV_GroupIndex) {
    if (!i) glowPresent=0;
    GroupMemoryBarrierWithGroupSync();
    float3 light=0;
    [unroll] for (int y=0;y<3;y++)
        [unroll] for (int x=0;x<3;x++)
            light+=g_pp_src1.Load(int3(group.xy*48+tid.xy+uint2(x,y)*16,0)).rgb;
    if (any(light>0)) InterlockedOr(glowPresent,1);
    GroupMemoryBarrierWithGroupSync();
    if (!i) glowActivity[group.xy]=glowPresent;
}
bool localGlow(int2 xy) {
    // 40 full-size pixels, plus filtering and the half-texel adjustment
    // for odd dimensions. Clamp the footprint just like the bloom sampler.
    int2 low=max(0,xy/2-22)/48;
    int2 high=min(max(0,int2(g_sun_color.xy)/2-1),xy/2+22)/48;
    return (glowMask.Load(int3(low,0))|glowMask.Load(int3(high,0))|
            glowMask.Load(int3(low.x,high.y,0))|glowMask.Load(int3(high.x,low.y,0)))!=0;
}

float4 BloomExtractPS(SkyPSIn p) : SV_TARGET {
    float3 c=g_pp_src0.SampleLevel(g_samp,p.uv,0).rgb;
    float peak=max(c.r,max(c.g,c.b));
    return float4(c*smoothstep(.63,1,peak),1);
}

float4 BloomBlurPS(SkyPSIn p) : SV_TARGET {
    float2 dir=g_sun_dir.xy;
    float3 acc=g_pp_src0.SampleLevel(g_samp,p.uv,0).rgb*.227027;
    [unroll] for(int i=1;i<=2;++i) {
        float2 offset=dir*(i==1?1.384615:3.230769);
        float weight=i==1?.316216:.070270;
        acc+=weight*(g_pp_src0.SampleLevel(g_clamp,p.uv+offset,0).rgb+
                     g_pp_src0.SampleLevel(g_clamp,p.uv-offset,0).rgb);
    }
    return float4(acc,1);
}

float3 glow(float2 uv) {
    // At mip zero the sampler replicates the edge texel. This also
    // accounts for the actual size of odd-resolution half buffers.
    return g_pp_src1.SampleLevel(g_clamp,uv,0).rgb;
}
// Smooth the short stair steps along contrast edges. A neighbor without
// coverage belongs to the game and must never enter this filter.
float3 smoothEdge(int2 xy,float3 center) {
    const int2 limit=int2(g_sun_color.xy)-1;
    const float3 luma=float3(.2126,.7152,.0722);
    float4 l=g_pp_src0.Load(int3(max(xy-int2(1,0),0),0));
    float4 r=g_pp_src0.Load(int3(min(xy+int2(1,0),limit),0));
    float4 u=g_pp_src0.Load(int3(max(xy-int2(0,1),0),0));
    float4 d=g_pp_src0.Load(int3(min(xy+int2(0,1),limit),0));
    float3 a=lerp(center,l.rgb,l.a),b=lerp(center,r.rgb,r.a);
    float3 c=lerp(center,u.rgb,u.a),e=lerp(center,d.rgb,d.a);
    float2 gradient=abs(float2(dot(a-b,luma),dot(c-e,luma)));
    float contrast=max(gradient.x,gradient.y);
    float horizontal=gradient.y/max(.001,gradient.x+gradient.y);
    float3 along=lerp(c+e,a+b,horizontal)*.5;
    return lerp(center,along,.48*smoothstep(.055,.24,contrast));
}

float3 unprojectPixel(float2 pixel,float z) {
    float2 ndc=pixel*g_sun_dir.xy*float2(2,-2)+float2(-1,1);
    float4 w=mul(float4(ndc,z,1),clipWorld);
    return w.xyz/(abs(w.w)>1e-8?w.w:1e-8);
}

// Trace with the receiver's interpolated normal. Differencing adjacent
// depths gives one plane per triangle and can cross a silhouette.
float3 floorReflection(float2 packedXZ,float3 P,float3 V,float scale,float3 lit) {
    float2 xz=(packedXZ*1023-512)/511;
    float3 N=float3(xz.x,sqrt(saturate(1-dot(xz,xz))),xz.y);
    float nv=saturate(dot(N,V));
    // A perturbed receiver can turn its reflection behind the visible
    // plane. Fade the screen-space trace through this narrow tangent band.
    // The surface shader still supplies its continuous sky reflection.
    float strength=smoothstep(.74,.96,N.y)*smoothstep(0,.12,nv)*(1-smoothstep(.28,.68,nv));
    if (strength<.01) return lit;
    float3 R=reflect(-V,N);
    float4 origin=mul(float4(P,1),worldClip);
    float4 direction=mul(float4(R,0),worldClip);
    float previous=0;
    [loop] for (int j=1;j<=14;++j) {
        float t=scale*(2*j+j*j*1.55);
        float4 h=origin+t*direction;
        if (h.w<=0 || h.z>=h.w || h.z<=0) break;
        float3 ndc=h.xyz/h.w;
        float2 uv=ndc.xy*float2(.5,-.5)+.5;
        if (any(uv<=0) || any(uv>=1)) break;
        int2 tap=min(int2(g_sun_color.xy)-1,int2(uv*g_sun_color.xy+.5));
        float depth=g_pp_depth.Load(int3(tap,0));
        if (depth>=ndc.z) { previous=t; continue; }
        if (previous<=0) break;
        // Refine the first crossing before checking thickness.
        [unroll] for(int k=0;k<5;++k) {
            float mid=(t+previous)*.5;
            float4 m=origin+mid*direction;
            // The captured projection puts pixel centers at integer
            // coordinates. Use the same nearest sample as the coarse march.
            float2 pixel=(m.xy/m.w*float2(.5,-.5)+.5)*g_sun_color.xy;
            int2 q=min(int2(g_sun_color.xy)-1,int2(pixel+.5));
            float z=g_pp_depth.Load(int3(q,0));
            if (z<m.z/m.w) { t=mid; tap=q; depth=z; }
            else previous=mid;
        }
        float3 hit=unprojectPixel(tap,depth);
        float gap=length(hit-(P+R*t))/scale;
        float rise=dot(hit-P,N)/scale;
        if (gap>9 || rise<2) break;
        // Fetch the subpixel hit rather than snapping to a single source
        // pixel. Reject footprints crossing uncovered game pixels.
        float4 refined=origin+t*direction;
        float2 hitUV=refined.xy/refined.w*float2(.5,-.5)+.5+.5*g_sun_dir.xy;
        float4 reflected=g_pp_src0.SampleLevel(g_clamp,hitUV,0);
        float border=min(min(hitUV.x,hitUV.y),min(1-hitUV.x,1-hitUV.y));
        float fade=smoothstep(0,.09,border)*(1-smoothstep(2,9,gap))
                   *smoothstep(2,4,rise)*smoothstep(.98,1,reflected.a);
        return lerp(lit,reflected.rgb,strength*fade*(.14+.36*fifth(1-nv)));
    }
    return lit;
}

// Screen-space visibility along the main light and a diffuse gather from
// nearby surfaces. Reject sky, invalid projection and off-screen samples.
float3 transport(int2 xy,float3 lit,float3 receiver,uint enabled) {
    if (worldEye.w==0) return lit;
    float z=g_pp_depth.Load(int3(xy,0));
    float3 P=unprojectPixel(xy,z);
    float3 dx=unprojectPixel(xy+int2(1,0),z)-P;
    float3 dy=unprojectPixel(xy+int2(0,1),z)-P;
    float footprint=max(.00001,max(length(dx),length(dy)));
    float3 sun=unitVector(emitters[0].source.xyz);
    float shade=0;
    float3 eye=unitVector(worldEye.xyz-P);
    float4 origin=mul(float4(P,1),worldClip);
    float4 direction=mul(float4(sun,0),worldClip);
    // Fetch both depth pairs before resolving either blocker. This keeps
    // independent texture reads in flight. Stop at the same first ray exit
    // as the scalar walk and accumulate in its original near-to-far order.
    struct RayTap { int2 pixel; float depth, rise; bool hit; };
    float epsilon=max(3.6e-7,(1-z+z*g_sun_dir.z)*.0012);
    int2 limit=int2(g_sun_color.xy);
    // Don't cast a second, screen-space sun shadow across light from
    // local lamps inside a closed room. Keep the diffuse gather and
    // reflection rays independent of daylight.
    float day=1;
    [branch] if (indirect.w>=0 && emitters[0].energy.w>0) {
        float3 gap=abs(P-worldEye.xyz);
        float3 at=fieldUV(P,1)+float3(0,.62/48.,0);
        day=lerp(1,skyVisibility(at,max(gap.x,max(gap.y,gap.z)),1),emitters[0].energy.w);
    }
    [branch] if (day>0) {
    [loop] for (int first=1;first<=10;first+=2) {
        RayTap pair[2];
        bool done=false,anyHit=false;
        [unroll] for (int j=0;j<2;++j) {
            int k=first+j;
            float t=footprint*(k*.9+k*k*.20);
            float4 clip=origin+direction*t;
            float3 projected=clip.xyz/(clip.w>0?clip.w:1);
            float2 st=projected.xy*float2(.5,-.5)+.5;
            done=done || clip.w<=0 || any(st<=0) || any(st>=1) || projected.z<=0 || projected.z>=1;
            // The second probe may already be outside the viewport.
            int2 q=min(limit-1,int2(saturate(st)*g_sun_color.xy+.5));
            int2 opposite=2*xy-q;
            float depth=g_pp_depth.Load(int3(q,0));
            float oppositeZ=g_pp_depth.Load(int3(opposite,0));
            // Device depth is affine over a projected triangle. Opposite
            // samples cancel the slope of a flat receiver.
            float rise=2*z-oppositeZ-depth;
            bool hit=!done && rise>epsilon && any(q!=xy) && depth<projected.z &&
                     all(opposite>=0) && all(opposite<limit);
            pair[j].pixel=q;
            pair[j].depth=depth;
            pair[j].rise=rise;
            pair[j].hit=hit;
            anyHit=anyHit || hit;
        }
        [branch] if (anyHit) {
            [unroll] for (int j=0;j<2;++j) {
                [branch] if (pair[j].hit) {
                    int k=first+j;
                    float t=footprint*(k*.9+k*k*.20);
                    float3 probe=P+t*sun;
                    float3 blocker=unprojectPixel(pair[j].pixel,pair[j].depth);
                    float separation=length(probe-blocker)/footprint;
                    float height=dot(blocker-P,eye)/footprint;
                    float blockerWeight=smoothstep(epsilon,epsilon*4,pair[j].rise);
                    float visible=blockerWeight*smoothstep(.75,2.25,height)*(1-smoothstep(4,18,separation));
                    float coverage=visible*(1-smoothstep(3,11,float(k)));
                    shade+=coverage*.34*(1-shade);
                }
            }
        }
        if (done) break;
    }
    shade*=day;
    }
    float3 bounce=0;
    static const int2 taps[8]={int2(5,0),int2(-5,0),int2(0,5),int2(0,-5),
                               int2(9,9),int2(9,-9),int2(-9,9),int2(-9,-9)};
    // Each bounce sample also serves as its opposite's depth reference.
    // Depth pairs can be flat even at a silhouette. Keep only taps with a
    // contribution before fetching color or reconstructing world positions.
    float depths[8],weights[8];

    [unroll] for (int j=0;j<8;++j) {
        int2 coord=xy+taps[j]*int(g_sun_color.z);
        depths[j]=g_pp_depth.Load(int3(coord,0));
    }
    uint activeTaps=0;
    [unroll] for (int j=0;j<8;++j) {
        int other=j<4?(j^1):(j^3);
        float rise=2*z-depths[j]-depths[other];
        weights[j]=smoothstep(.002,.012,rise/max(.0001,1-z+z*g_sun_dir.z));
        if (weights[j]>0) activeTaps|=1u<<j;
    }
    // Walk low to high to preserve the exact order of floating-point sums.
    // Rebuild the offset instead of dynamically indexing a coordinate array.
    [loop] while (activeTaps) {
        int j=firstbitlow(activeTaps);
        activeTaps&=activeTaps-1;
        int2 q=xy+taps[j]*int(g_sun_color.z),opposite=2*xy-q;
        if (any(min(q,opposite)<0) || any(max(q,opposite)>=limit)) continue;
        float4 hit=g_pp_src0.Load(int3(q,0));
        float hitZ=depths[j],bounceWeight=weights[j];
        float3 delta=(unprojectPixel(q,hitZ)-P)/footprint;
        float d2=dot(delta,delta);
        float cosine=saturate(dot(eye,delta)*rsqrt(1+d2));
        bounce+=bounceWeight*step(.5,hit.a)*hit.rgb*hit.rgb*cosine*(1-smoothstep(180,960,d2));
    }
    [branch] if ((enabled&8) && receiver.r>.02)
        lit=lerp(lit,floorReflection(receiver.gb,P,eye,footprint,lit),receiver.r);
    float3 energy=lit*lit*(1-.57*shade)+lit*bounce*.082;
    return sqrt(max(0,energy));
}

float4 compositeColor(SkyPSIn p,uint enabled) {
    int2 xy=int2(p.pos.xy);
    float4 center=g_pp_src0.Load(int3(xy,0));
    if (center.a<.5) return center; // Preserve material alpha and unfiltered sub-threshold samples.
    float3 c=(enabled&98304u)==32768u?smoothEdge(xy,center.rgb):center.rgb;
    if (enabled&65536u) {
        float4 response=g_pp_response.Load(int3(xy,0));
        c=transport(xy,c,response.rgb,enabled);
        // Reserve byte 254 in covered World pixels for the depth-only handoff.
        // Reassign a coincident material value to ordinary opaque coverage.
        if (abs(center.a-254./255.)<.5/255.) center.a=1;
        if (abs(response.a-1./3.)<.1) center.a=254./255.;
    }
    if (enabled&(32|64|128|512)) {
        int2 limit=int2(g_sun_color.xy)-1;
        float z=g_pp_depth.Load(int3(xy,0));
        float base=max(.0001,1-z+z*g_sun_dir.z);
        // Convert relative camera depth to a gap in receiver pixels.
        // The length of the Y column removes the camera rotation.
        float focal=0;
        if ((enabled&65536u) && worldEye.w!=0)
            focal=.5*g_sun_color.y*length(float3(worldClip[0].y,worldClip[1].y,worldClip[2].y));
        // Estimate the receiver plane from the nearer depth difference
        // on each axis. Device Z is affine on a projected triangle. A
        // silhouette in the opposite diagonal must not turn a flat floor
        // into a cavity. Each of the eight depths also supplies the
        // reverse tap for curvature, except at a clamped screen edge.
        static const int2 offsets[8]={int2(1,0),int2(0,1),int2(-1,0),int2(0,-1),
            int2(3,3),int2(-3,3),int2(-3,-3),int2(3,-3)};
        int2 coords[8];
        float levels[8];
        const int r=int(g_sun_color.z);
        [unroll] for(int i=0;i<8;++i) {
            coords[i]=clamp(xy+r*offsets[i],0,limit);
            levels[i]=g_pp_depth.Load(int3(coords[i],0));
        }
        float2 forward=z-float2(levels[0],levels[1]);
        float2 backward=float2(levels[2],levels[3])-z;
        float2 slope=(abs(forward)<abs(backward)?forward:backward)/base;
        float occlusion=0,contour=0,ink=0,edge=0;
        float3 bounced=0,local=0;
        [unroll] for(int i=0;i<8;++i) {
            int2 tap=coords[i];
            float4 other=g_pp_src0.Load(int3(tap,0));
            float tapZ=levels[i];
            float diff=(z-tapZ)/base;
            float curvature=1;
            if (enabled&65536u) {
                int2 opposite=clamp(2*xy-tap,0,limit);
                // The tap pairs are (0,2), (1,3), (4,6), (5,7).
                // Mirror the actual tap when clipping shortened the offset.
                float oppositeZ=levels[i^2];
                [branch] if (any(tap!=xy+r*offsets[i])) oppositeZ=g_pp_depth.Load(int3(opposite,0));
                float second=(2*z-tapZ-oppositeZ)/base;
                curvature=smoothstep(.01,.05,abs(second));
            }
            float nearby=1-smoothstep(.25,1.5,abs(diff));
            float weight=(enabled&65536u?step(.5,other.a):other.a)*nearby;
            // A raised glove can overlap the carpet in screen space.
            // Fade out contact and local bleed once their separation
            // exceeds a few tap radii. Keep the foreground ink independent.
            float contact=weight;
            float horizon=curvature*smoothstep(.006,.12,diff);
            float bleed=saturate(abs(diff)*20);
            if (focal>0) {
                float gap=diff*focal/max(.001,1+diff);
                float radius=(i<4?1:4.24264)*g_sun_color.z;
                contact*=1-smoothstep(1.5*radius,4*radius,abs(gap));
                float rise=diff-dot(slope,float2(offsets[i]));
                float height=rise*focal/max(.001,1+diff);
                horizon=smoothstep(.3*radius,2*radius,height);
                bleed=saturate(abs(rise)*20);
            }
            occlusion+=contact*horizon;
            bounced+=contact*max(0,other.rgb-c)*bleed;
            if ((enabled&98304u)==98304u) {
                ink+=curvature*step(.5,other.a)*smoothstep(.026,.145,-diff)*(i<4?.19:.06);
                edge=max(edge,smoothstep(.008,.07,abs(diff)));
            }
            if(i<4) {
                contour=max(contour,curvature*other.a*smoothstep(.04,.18,-diff));
                local+=weight*(c-other.rgb);
            }
        }
        if ((enabled&98304u)==98304u) {
            // Integrate silhouette coverage instead of a binary max.
            contour=smoothstep(.035,.63,ink);
            local*=1-edge;
        }
        if(enabled&32) c*=saturate(1-.072*occlusion*(1+earRows[0].y));
        if(enabled&64) c=lerp(c,c*float3(.42,.46,.56),contour*.65);
        if(enabled&128) c+=clamp(local*.12,-.055,.055)*(1+earRows[0].z);
        if(enabled&512) c+=bounced*.055;
    }
    [branch] if (g_sun_color.w==0 || localGlow(xy)) {
        if (enabled&16) c+=glow(p.uv)*.24*(1-saturate(c))*(1+earRows[0].x);
        if (enabled&1024) {
            float3 streak=0;
            [unroll] for(int j=1;j<=5;++j) {
                float2 d=float2(g_sun_dir.x*j*j*1.6,0);
                streak+=(glow(p.uv+d)+glow(p.uv-d))*(6-j);
            }
            c+=streak*float3(.004,.005,.006);
        }
        if (enabled&16384) {
            // Two diagonal pairs of diffraction rays from the blurred highlights.
            // Suppress the core so large uniformly bright areas stay unchanged.
            float3 rays=0;
            [unroll] for (int i=1;i<=3;++i) {
                float2 offset=g_sun_dir.xy*(i*i*1.25)*g_sun_color.z;
                float2 crossOffset=offset*float2(-1,1);
                rays+=(4-i)*(glow(p.uv+offset)+glow(p.uv-offset)
                             +glow(p.uv+crossOffset)+glow(p.uv-crossOffset));
            }
            c+=max(0,rays/24-glow(p.uv))*float3(.20,.17,.14)*(1-saturate(c));
        }
    }
    if (enabled&2048) {
        // Radial scattering from visible highlights toward a projected light.
        float2 delta=(g_camera_pos.xy-p.uv)*.045;
        float3 shafts=0;
        // Break up repeated silhouettes at regularly spaced ray taps.
        // Stable screen-space stratification survives camera stops.
        float jitter=frac(52.982*frac(dot(floor(p.uv/g_sun_dir.xy),float2(.06711,.005837))))-.5;
        [unroll] for(int k=1;k<=12;++k) shafts+=glow(p.uv+delta*(k+jitter))*(13-k);
        c+=shafts*.0026*(1-saturate(c))*(1+earRows[0].w);
    }
    if (enabled&256) {
        float l=dot(c,float3(.2126,.7152,.0722));
        c=lerp(l.xxx,c,1.13);
        c=lerp(c,c*c*(3-2*c),.22);
        c+=float3(.035,.012,-.016)*smoothstep(.45,1,l)
          +float3(-.008,.005,.025)*(1-smoothstep(.05,.52,l));
    }
    return float4(saturate(c),center.a);
}

// Resolve the finished World image, including contact shadows and ink.
// Four half-texel samples form a 3x3 tent. Never let a quadrant containing
// uncovered pixels contribute to the game-facing color or change its alpha.
float4 WorldResolvePS(SkyPSIn p) : SV_TARGET {
    float4 center=g_pp_src0.Load(int3(int2(p.pos.xy),0));
    if (center.a<.5) return center;
    float3 sum=0;
    float contrast=0;
    float2 gradient=0;
    [unroll] for (int j=-1;j<=1;j+=2)
    [unroll] for (int i=-1;i<=1;i+=2) {
        float4 tap=g_pp_src0.SampleLevel(g_clamp,p.uv+.5*float2(i,j)*g_sun_dir.xy,0);
        float3 delta=tap.a>=254./255.?tap.rgb-center.rgb:0;
        float luma=dot(delta,float3(.2126,.7152,.0722));
        gradient+=luma*float2(i,j);
        contrast=max(contrast,abs(luma));
        sum+=delta;
    }
    // The four quadrants form a Sobel gradient. Extend the filter along
    // coherent edges to cover staircase corners without widening flat
    // horizontal or vertical lines. Opposed gradients on fine detail
    // cancel, leaving the original tent there.
    float span=max(abs(gradient.x),abs(gradient.y));
    float directional=smoothstep(.05,.22,span);
    // Opposite slopes cancel on thin colored highlights. A smooth
    // gradient has almost zero residual against the tent average, but
    // a narrow highlight can differ strongly in a single channel even
    // with very little luma contrast.
    float3 residual=abs(sum)*.25;
    contrast=max(contrast,max(residual.x,max(residual.y,residual.z)));
    // A silhouette no longer has a dark fringe on the background.
    // Give the tent more weight only where adjacent depths separate,
    // preserving the response on painted lines within a single surface.
    // Gather on opposite corners. The first quad contains left, center,
    // top in xyz and the second contains bottom and right in xz.
    // Below both smoothstep thresholds neither the tent nor the
    // directional pass can affect this pixel. Depth then has no weight.
    [branch] if (contrast<=.026 && directional<=0) return center;
    float2 corner=floor(p.pos.xy)*g_sun_dir.xy;
    float4 upper=g_pp_depth.GatherRed(g_clamp,corner);
    float4 lower=g_pp_depth.GatherRed(g_clamp,corner,int2(1,1));
    float z=upper.y;
    float4 jump=abs(float4(upper.xz,lower.xz)-z);
    float peak=max(max(jump.x,jump.y),max(jump.z,jump.w));
    float edge=smoothstep(.012,.06,peak/max(.0001,1-z+z*g_sun_dir.z));
    float blend=lerp(.185,.245,edge)*smoothstep(.026,lerp(.115,.075,edge),contrast);
    float3 color=center.rgb+sum*blend;
    [branch] if (directional>0) {
        float2 offset=float2(-gradient.y,gradient.x)*(1.35/span)*g_sun_dir.xy;
        float4 a=g_pp_src0.SampleLevel(g_clamp,p.uv+offset,0);
        float4 b=g_pp_src0.SampleLevel(g_clamp,p.uv-offset,0);
        float3 along=(a.a>=254./255.?a.rgb-center.rgb:0)+(b.a>=254./255.?b.rgb-center.rgb:0);
        color+=.125*directional*along;
    }
    return float4(color,center.a);
}

float4 BloomCompositePS(SkyPSIn p) : SV_TARGET {
    return compositeColor(p,features);
}

// Compile the complete World stack without per-pixel feature switches.
float4 WorldCompositePS(SkyPSIn p) : SV_TARGET {
    return compositeColor(p,131071u);
}
