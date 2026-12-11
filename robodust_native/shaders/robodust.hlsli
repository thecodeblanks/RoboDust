// Every shader RoboDust draws with. A port of Shaders.metal from RoboDust for macOS by Raufan
// (github.com/muhraufan/robodust, MIT). Coordinates are points with a top-left origin, y down.
// Each entry point is compiled on its own by a tiny file next to this one.

// ---------- shared ----------
cbuffer Globals : register(b1) { float2 viewport; float time; float gpad; };

float4 toClip(float2 p) { return float4(p.x / viewport.x * 2 - 1, 1 - p.y / viewport.y * 2, 0, 1); }
static const float2 kQuad[6] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1) };

SamplerState sLinear : register(s0);      // linear, clamp
SamplerState sMip : register(s1);         // trilinear + anisotropic, clamp

// ---------- wallpaper + freshly vacuumed lanes ----------
struct BgOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
Texture2D wallTex : register(t0);
Texture2D trackTex : register(t1);

BgOut bgVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid]; BgOut o;
    o.pos = float4(q, 0, 1); o.uv = float2(q.x * .5 + .5, .5 - q.y * .5);
    return o;
}
float4 bgFS(BgOut i) : SV_Target {
    float4 c = wallTex.Sample(sLinear, i.uv);
    // Wide blur: the nap should read as a soft sheen with no visible edge.
    float tw, th; trackTex.GetDimensions(tw, th);
    float2 texel = 1.0 / float2(tw, th);
    float4 t = 0; float wsum = 0;
    [unroll] for (int y = -2; y <= 2; y++) [unroll] for (int x = -2; x <= 2; x++) {
        float w = exp(-float(x * x + y * y) * 0.32);
        t += trackTex.Sample(sLinear, i.uv + float2(x, y) * texel * 9.0) * w; wsum += w;
    }
    t /= wsum;
    float presence = t.r;
    if (presence > 0.004) {
        // Carpet-style nap: lanes driven in opposite directions catch the light differently.
        float nap = (t.g - .5) * 2;
        c.rgb += presence * nap * 0.017 * (0.5 + c.rgb);
    }
    return float4(c.rgb, 1);
}

// Track buffer stamps: r presence, g direction, b wheels.
cbuffer StampU : register(b0) { float2 st_center; float2 st_half; float st_angle; float st_dir; float st_pad0; float st_pad1; };
struct StampOut { float4 pos : SV_Position; float2 q : TEXCOORD0; float dir : TEXCOORD1; };
StampOut stampVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid]; float c = cos(st_angle), s = sin(st_angle);
    float2 l = q * st_half; float2 w = st_center + float2(c * l.x - s * l.y, s * l.x + c * l.y);
    StampOut o; o.pos = toClip(w); o.q = q; o.dir = st_dir; return o;
}
float4 stampFS(StampOut i) : SV_Target {
    float side = abs(i.q.y);
    if (side > .98 || abs(i.q.x) > .98) discard;
    float wheels = smoothstep(.09, .03, abs(side - .62));
    return float4(1, i.dir, wheels, 1);
}
cbuffer FadeU : register(b0) { float fadeAmount; float3 fadePad; };
float4 fadeVS(uint vid : SV_VertexID) : SV_Position { return float4(kQuad[vid], 0, 1); }
float4 fadeFS(float4 p : SV_Position) : SV_Target { return float4(fadeAmount, 0, 0, 0); }

// ---------- icons and labels ----------
struct Sprite {
    float2 center; float2 half_;
    float2 intake; float angle; float scale;
    float alpha; uint slice; float pull; float agit;
    float4 tint;
    float2 shadowOffset; float shadowAlpha; float pad;
};
StructuredBuffer<Sprite> sprites : register(t1);
cbuffer SpriteBase : register(b0) { uint spriteBase; uint gridN; uint2 spritePad; };
Texture2DArray spriteTex : register(t0);
struct SpriteOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float alpha : TEXCOORD1; nointerpolation uint slice : TEXCOORD2; float4 tint : TEXCOORD3; float shadowAlpha : TEXCOORD4; };

float2 gridVertex(uint vid) {
    // 14x14 cell mesh per sprite: fine enough to bend smoothly into the intake.
    uint n = gridN;
    uint cell = vid / 6, corner = vid % 6;
    float fn = float(n);
    float2 a = float2(float(cell % n) / fn - 0.5, float(cell / n) / fn - 0.5);
    float2 offs[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };
    return a + offs[corner] / fn;
}

float2 warp(Sprite I, float2 q) {
    float c = cos(I.angle), s = sin(I.angle);
    float2 l = q * I.half_ * 2.0 * I.scale;
    float2 w = I.center + float2(c * l.x - s * l.y, s * l.x + c * l.y);

    // Before it goes: the corners nearest the robot are already reaching for it.
    float2 toI = I.intake - w; float dist = length(toI);
    float reach = saturate(1.0 - dist / 300.0);
    if (dist > 1.0) w += toI / dist * I.agit * reach * reach * 34.0;

    if (I.pull > 0.0) {
        float2 axisV = I.intake - I.center; float axisL = max(length(axisV), 1.0);
        float2 A = axisV / axisL;
        float extent = max(length(I.half_) * I.scale, 1.0);
        float rel = dot(w - I.center, A) / extent;                  // +1 near edge, -1 far edge
        float tv = saturate(I.pull * 1.75 - 0.75 * (0.5 - 0.5 * rel));
        float e = tv * tv * (3.0 - 2.0 * tv);
        float2 d = w - I.intake;
        float along = dot(d, A);
        float2 perp = d - A * along;
        w = I.intake + A * along * (1.0 - e) + perp * pow(1.0 - e, 2.2);
    }
    return w;
}

SpriteOut spriteVS(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    Sprite I = sprites[spriteBase + iid];
    float2 q = gridVertex(vid);
    SpriteOut o;
    o.pos = toClip(warp(I, q));
    o.uv = q + .5; o.alpha = I.alpha; o.slice = I.slice; o.tint = I.tint; o.shadowAlpha = 0;
    return o;
}
SpriteOut spriteShadowVS(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    Sprite I = sprites[spriteBase + iid];
    float2 q = gridVertex(vid);
    SpriteOut o;
    o.pos = toClip(warp(I, q) + I.shadowOffset);
    o.uv = q + .5; o.alpha = I.alpha; o.slice = I.slice; o.tint = float4(0, 0, 0, 0); o.shadowAlpha = I.shadowAlpha;
    return o;
}
float4 spriteFS(SpriteOut i) : SV_Target {
    float4 c = spriteTex.Sample(sMip, float3(i.uv, i.slice));
    c.rgb = lerp(c.rgb, i.tint.rgb * c.a, i.tint.a);
    return c * i.alpha;
}
float4 spriteShadowFS(SpriteOut i) : SV_Target {
    float a = spriteTex.SampleBias(sMip, float3(i.uv, i.slice), 2.2).a;
    return float4(0, 0, 0, a * i.shadowAlpha * i.alpha);
}

// ---------- particles ----------
struct Part { float2 pos; float size; float ang; float4 color; float chip; float pad0; float pad1; float pad2; };
StructuredBuffer<Part> parts : register(t1);
struct PartOut { float4 pos : SV_Position; float2 q : TEXCOORD0; float4 color : TEXCOORD1; float chip : TEXCOORD2; };
PartOut partVS(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    Part I = parts[iid];
    float2 q = kQuad[vid]; float c = cos(I.ang), s = sin(I.ang);
    float2 l = q * I.size; if (I.chip > .5) l.y *= .55;
    PartOut o; o.pos = toClip(I.pos + float2(c * l.x - s * l.y, s * l.x + c * l.y));
    o.q = q; o.color = I.color; o.chip = I.chip; return o;
}
float4 partFS(PartOut i) : SV_Target {
    float a = i.chip > .5 ? 1.0 : smoothstep(1.0, .35, length(i.q));
    return float4(i.color.rgb * i.color.a * a, i.color.a * a);
}

// ---------- shared by the procedural objects ----------
struct QuadOut { float4 pos : SV_Position; float2 p : TEXCOORD0; };  // p in world points, relative to centre

// Lighting shared by robot and dock. Light comes from upper-left of the screen, always.
float3 studio(float3 r) {
    // A large softbox up and to the left, a dim strip opposite, dark room otherwise.
    float box = smoothstep(.06, .34, -r.x * .55 - r.y * .78) * smoothstep(1.0, .55, abs(r.x * .78 - r.y * .55));
    float strip = smoothstep(.72, .92, r.x * .5 + r.y * .85) * .22;
    return float3(.16, .17, .19) + float3(1.0, .98, .95) * box * .95 + float3(.75, .85, 1) * strip;
}
struct Mat { float3 albedo; float gloss; float metal; float emis; float3 emisColor; };
float3 shade(float3 N, Mat m, float ao) {
    float3 L = normalize(float3(-.46, -.62, .64));
    float diff = saturate(dot(N, L) * .78 + .22);
    float sky = .52 + .48 * N.z;
    float3 col = m.albedo * (diff * float3(1.02, 1, .97) * .84 + sky * float3(.40, .42, .46));
    float3 V = float3(0, 0, 1);
    float3 R = reflect(-V, N);
    float fres = pow(1 - saturate(N.z), 3.0);
    float3 H = normalize(L + V);
    float sp = pow(saturate(dot(N, H)), lerp(14.0, 180.0, m.gloss)) * lerp(.12, 1.5, m.gloss);
    col += sp;
    float refl = lerp(.03, .42, m.gloss) + fres * .5;
    col = lerp(col, studio(R) * lerp(float3(1, 1, 1), m.albedo * 1.3, m.metal), refl * lerp(.5, 1.0, m.gloss));
    col *= ao;
    col += m.emisColor * m.emis;
    return col;
}
float sdBox(float2 p, float2 b, float r) { float2 d = abs(p) - b + r; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r; }
float groove(float d, float w) { return smoothstep(w, 0.0, abs(d)); }

Texture2D logoTex : register(t0);

// ---------- robot ----------
cbuffer RobotU : register(b0) {
    float2 rb_center; float rb_radius; float rb_heading;
    float rb_lidar; float rb_bumper; float rb_binFill; float rb_ledPulse;
    float4 rb_led;
    float rb_alpha; float rb_shakeX; float rb_shakeY; float rb_lift;
};

float robotHeight(float2 l, out int mat, out float ao) {
    float r = length(l);
    float ang = atan2(l.y, l.x);
    // Body: a fat rounded shell with a very slight crown.
    float e = saturate((1.0 - r) / .14);
    float h = .30 * sqrt(1.0 - (1.0 - e) * (1.0 - e)) + .035 * (1.0 - r * r);
    mat = 0; ao = 1;

    // Bumper arc wraps the front; it physically moves in when struck.
    float inner = .845 - rb_bumper * .018;
    bool front = abs(ang) < 1.85;
    float seam = groove(r - inner, .012) * (front ? 1.0 : 0.0);
    float endA = abs(abs(ang) - 1.85) * r;
    float seamEnd = groove(endA, .012) * step(inner, r) * step(r, .99);
    h -= .05 * max(seam, seamEnd);
    ao *= 1 - .72 * max(seam, seamEnd);
    if (front && r > inner) {
        mat = 1;
        // Dark sensor window along the leading edge.
        if (abs(ang) < .72 && r > .905 && r < .977) mat = 2;
    }

    // Graphite top plate, glossy, inset slightly.
    float plate = r - .70;
    float plateRim = groove(plate, .010);
    if (plate < 0) { h -= .010; h += .085 * (1.0 - (r * r) / (.70 * .70)); mat = 3; }
    ao *= 1 - .45 * plateRim;

    // Hairline cut for the bin lid at the rear.
    float2 lidP = l - float2(-.46, 0);
    float lid = sdBox(lidP, float2(.135, .38), .07);
    if (plate < 0) { h -= .010 * groove(lid, .007); ao *= 1 - .4 * groove(lid, .006); }

    // Button pill.
    float2 pp = l - float2(-.17, 0);
    float pill = sdBox(pp, float2(.04, .17), .04);
    if (pill < 0) { mat = 4; h += .005; }
    ao *= 1 - .4 * groove(pill, .008);
    float b1 = length(l - float2(-.17, .085)) - .03, b2 = length(l - float2(-.17, -.085)) - .03;
    if (b1 < 0 || b2 < 0) { mat = 5; h -= .004; }

    // Lidar turret: the one thing that stands proud of the body.
    float2 tp = l - float2(.27, 0);
    float td = length(tp);
    float tR = .265;
    float te = saturate((tR - td) / .05);
    h += .11 * sqrt(1.0 - (1.0 - te) * (1.0 - te));
    if (td < tR) {
        mat = 6;
        if (td < .185) { mat = 7; h += .045 * (1.0 - td * td / (.185 * .185)); }
    }
    ao *= 1 - .55 * smoothstep(tR + .05, tR, td) * step(tR, td);
    return h;
}

QuadOut robotVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid] * rb_radius * 1.03;
    QuadOut o; o.pos = toClip(rb_center + q + float2(rb_shakeX, rb_shakeY)); o.p = q; return o;
}

float4 robotFS(QuadOut i) : SV_Target {
    float2 wp = i.p / rb_radius;
    float rr = length(wp);
    float px = fwidth(i.p.x) / rb_radius;
    float edge = smoothstep(1.0, 1.0 - px * 1.5, rr);
    if (edge <= 0) discard;
    float c = cos(-rb_heading), s = sin(-rb_heading);
    float2 l = float2(c * wp.x - s * wp.y, s * wp.x + c * wp.y);

    int mat, mm; float ao, aa;
    const float E = .0035;
    float h0 = robotHeight(l, mat, ao);
    float hx = robotHeight(l + float2(E, 0), mm, aa) - robotHeight(l - float2(E, 0), mm, aa);
    float hy = robotHeight(l + float2(0, E), mm, aa) - robotHeight(l - float2(0, E), mm, aa);
    float2 g = float2(hx, hy) / (2 * E);
    // Back to world space so the light never rotates with the robot.
    float cw = cos(rb_heading), sw = sin(rb_heading);
    float2 gw = float2(cw * g.x - sw * g.y, sw * g.x + cw * g.y);
    float3 N = normalize(float3(-gw * 1.05, 1));

    Mat m; m.albedo = float3(.90, .90, .88); m.gloss = .28; m.metal = 0; m.emis = 0; m.emisColor = float3(0, 0, 0);
    if (mat == 1) { m.albedo = float3(.84, .84, .83); m.gloss = .20; }                     // bumper
    else if (mat == 2) { m.albedo = float3(.018, .019, .022); m.gloss = 1; }               // sensor window
    else if (mat == 3) { m.albedo = float3(.055, .058, .065); m.gloss = .72; }             // top plate
    else if (mat == 4) { m.albedo = float3(.035, .035, .04); m.gloss = .4; }               // pill
    else if (mat == 5) { m.albedo = float3(.72, .73, .75); m.gloss = .5; m.metal = .6; }   // buttons
    else if (mat == 6) { m.albedo = float3(.62, .62, .62); m.gloss = .16; }                // turret skirt
    else if (mat == 7) { m.albedo = float3(.015, .016, .02); m.gloss = 1; }                // turret dome

    // Spinning laser head, seen through the smoked dome.
    float2 tp = l - float2(.27, 0);
    float td = length(tp);
    float3 extra = float3(0, 0, 0);
    if (mat == 7) {
        float2 gl = float2(cos(rb_lidar), sin(rb_lidar)) * .105;
        extra += float3(.45, .85, 1.0) * exp(-dot(tp - gl, tp - gl) * 1500.0) * .9;
        extra += float3(.45, .85, 1.0) * exp(-dot(tp + gl * .9, tp + gl * .9) * 2600.0) * .25;
    }
    // Status ring around the turret.
    float ring = groove(td - .225, .009);
    float pulse = .62 + .38 * sin(rb_ledPulse * 3.0);
    m.emis = ring * pulse * 1.15;
    m.emisColor = rb_led.rgb;
    // Button glyph glow.
    float glow1 = exp(-pow(length(l - float2(-.17, .085)) / .022, 2));
    extra += rb_led.rgb * glow1 * .5;

    // Logotype on the graphite plate.
    float2 luv = float2((l.y + .31) / .62, (-l.x - .42) / .218);
    if (all(luv > 0.0) && all(luv < 1.0) && length(l) < .70) {
        float la = logoTex.Sample(sLinear, luv).a;
        m.albedo = lerp(m.albedo, float3(.62, .64, .68), la * .85);
    }

    float3 col = shade(N, m, ao) + extra;
    // Grounding: the rim rolls off a touch into its own shadow.
    col *= lerp(.7, 1.0, smoothstep(1.0, .90, rr));
    return float4(col * edge * rb_alpha, edge * rb_alpha);
}

// Rotating side brush; blurs into a disc as it speeds up.
cbuffer BrushU : register(b0) { float2 br_center; float br_radius; float br_angle; float br_speed; float br_alpha; float br_sign; float br_pad; };
QuadOut brushVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid] * br_radius;
    QuadOut o; o.pos = toClip(br_center + q); o.p = q; return o;
}
float4 brushFS(QuadOut i) : SV_Target {
    float2 p = i.p / br_radius;
    float r = length(p);
    if (r > 1) discard;
    float a = atan2(p.y, p.x) * br_sign - br_angle;
    float blur = saturate(br_speed / 26.0);
    float total = 0;
    [unroll] for (int k = 0; k < 3; k++) {
        // Bristle arms curve backwards against the spin.
        float armA = a + k * 2.0944 - r * .55;
        armA = atan2(sin(armA), cos(armA));
        float w = lerp(.035, .46, blur) + .07 * (1 - r);
        float m = exp(-armA * armA / (w * w));
        float fray = .72 + .28 * sin(armA * 60.0 + r * 3.0);
        total += m * fray;
    }
    float fade = smoothstep(1.0, .78, r);
    float alpha = saturate(total) * fade * lerp(.96, .52, blur);
    float hub = smoothstep(.17, .13, r);
    float3 bristle = lerp(float3(.10, .10, .11), float3(.62, .62, .66), r * r);
    float3 col = lerp(bristle, float3(.04, .04, .04), hub);
    float aOut = max(alpha, hub) * br_alpha;
    return float4(col * aOut, aOut);
}

// Soft drop shadows.
cbuffer ShadowU : register(b0) { float2 sh_center; float sh_radius; float sh_strength; float2 sh_offset; float sh_blur; float sh_kind; float2 sh_halfBox; float sh_angle; float sh_pad; };
QuadOut shadowVS(uint vid : SV_VertexID) {
    float2 ext = sh_kind > .5 ? (sh_halfBox + sh_blur * 2 + 6) : float2(sh_radius + sh_blur * 2 + 6, sh_radius + sh_blur * 2 + 6);
    float c = cos(sh_angle), s = sin(sh_angle);
    float2 l = kQuad[vid] * ext; float2 q = float2(c * l.x - s * l.y, s * l.x + c * l.y);
    QuadOut o; o.pos = toClip(sh_center + sh_offset + q); o.p = q; return o;
}
float4 shadowFS(QuadOut i) : SV_Target {
    float d;
    if (sh_kind > .5) {
        float c = cos(-sh_angle), s = sin(-sh_angle);
        float2 l = float2(c * i.p.x - s * i.p.y, s * i.p.x + c * i.p.y);
        d = sdBox(l, sh_halfBox, sh_radius);
    } else { d = length(i.p) - sh_radius; }
    float a = 1 - smoothstep(-sh_blur, sh_blur, d);
    a = a * a * (3 - 2 * a);
    return float4(0, 0, 0, a * sh_strength);
}

// ---------- dock ----------
cbuffer DockU : register(b0) {
    float2 dk_center; float dk_radius; float dk_alpha; float dk_bag; float dk_glow; float dk_ledPulse; float dk_pad0; float4 dk_led;
    float2 dk_quadCenter; float2 dk_quadHalf;
};
QuadOut dockVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid] * dk_quadHalf;
    QuadOut o; o.pos = toClip(dk_quadCenter + q); o.p = q; return o;
}
float dockHeight(float2 d, out int mat, out float ao) {
    // d: x sideways, y outward from the back wall, in robot radii, origin at docked robot centre.
    ao = 1; mat = 0;
    float rampD = sdBox(d - float2(0, -.20), float2(1.14, .98), .24);
    float h = 0;
    if (rampD < 0) {
        float e = saturate(-rampD / .05);
        h = .05 * sqrt(1 - (1 - e) * (1 - e));
        mat = 1;
        // Non-slip ribs fade towards the lip.
        float rib = sin(d.y * 90.0) * smoothstep(.72, .1, d.y) * .0022 * smoothstep(-.06, -.2, rampD);
        h += rib;
    }
    // Charge contacts.
    float2 cp = float2(abs(d.x) - .42, d.y + .78);
    float contact = sdBox(cp, float2(.13, .04), .03);
    if (contact < 0 && rampD < 0) { mat = 2; h += .012; }

    // Tower behind the robot.
    float2 tc = d - float2(0, -1.50);
    float tower = sdBox(tc, float2(1.26, .58), .30);
    if (tower < 0) {
        float e = saturate(-tower / .13);
        h = .40 * sqrt(1 - (1 - e) * (1 - e));
        mat = 3;
        // Bag window.
        float win = sdBox(d - float2(0, -1.50), float2(.76, .29), .11);
        if (win < 0) { mat = 4; h = .34; }
        ao *= 1 - .6 * groove(win, .014);
        // Vents at each end.
        float2 vp = float2(abs(d.x) - 1.05, d.y + 1.50);
        if (abs(vp.x) < .09 && abs(vp.y) < .26) {
            float slit = smoothstep(.2, .7, sin(vp.y * 62.0));
            h -= .014 * slit; ao *= 1 - .55 * slit;
        }
    }
    ao *= 1 - .5 * groove(tower, .02);
    return h;
}
float4 dockFS(QuadOut i) : SV_Target {
    // The fragment wants coordinates relative to the docked robot centre. Dock faces up the screen: outward = -y.
    float2 rel = i.p + dk_quadCenter - dk_center;
    float2 d = float2(rel.x, -rel.y) / dk_radius;
    int mat, mm; float ao, aa;
    const float E = .004;
    float h0 = dockHeight(d, mat, ao);
    float hx = dockHeight(d + float2(E, 0), mm, aa) - dockHeight(d - float2(E, 0), mm, aa);
    float hy = dockHeight(d + float2(0, E), mm, aa) - dockHeight(d - float2(0, E), mm, aa);
    if (h0 <= 0.0001) discard;
    float2 g = float2(hx, -hy) / (2 * E);
    float3 N = normalize(float3(-g, 1));
    Mat m; m.albedo = float3(.9, .9, .88); m.gloss = .3; m.metal = 0; m.emis = 0; m.emisColor = float3(0, 0, 0);
    float3 extra = float3(0, 0, 0);
    if (mat == 1) { m.albedo = float3(.10, .105, .115); m.gloss = .18; }
    if (mat == 2) { m.albedo = float3(.95, .78, .42); m.gloss = .85; m.metal = 1; }
    if (mat == 4) {
        // Dust bag behind smoked glass: a pillow that grows and glows as it fills.
        float2 w = d - float2(0, -1.50);
        float fill = dk_bag;
        float bx = .72 * (.3 + .7 * sqrt(fill));
        float bag = sdBox(w, float2(bx, .25), .10);
        float inside = smoothstep(.01, -.01, bag);
        float puff = sqrt(saturate(-bag / .13));
        float3 base = float3(.04, .045, .05);
        float wr = sin(w.x * 21.0 + w.y * 11.0) * sin(w.y * 37.0 - w.x * 9.0);
        float3 bagc = lerp(float3(.34, .36, .39), float3(.72, .73, .74), puff) * (1 + .04 * wr);
        m.albedo = lerp(base, bagc, inside * .85);
        m.gloss = .9;
        extra += float3(.25, .6, .9) * dk_glow * .24 * (.3 + inside);
    }
    // LED strip along the tower's front edge.
    float2 lp = d - float2(0, -.98);
    if (abs(lp.x) < .34 && abs(lp.y) < .012 + .004) {
        m.emis = (.65 + .35 * sin(dk_ledPulse * 2.4)) * 1.1;
        m.emisColor = dk_led.rgb;
    }
    float3 col = shade(N, m, ao) + extra;
    float2 luv = float2((d.x + .34) / .68, (d.y + 2.03 - .04) / .19);
    if (all(luv > 0.0) && all(luv < 1.0)) {
        float la = logoTex.Sample(sLinear, float2(luv.x, 1 - luv.y)).a;
        col = lerp(col, float3(.32, .33, .35), la * .85);
    }
    float a = dk_alpha * smoothstep(0.0, .012, h0);
    return float4(col * a, a);
}

// ---------- lidar sweep ----------
cbuffer LidarU : register(b0) { float2 ld_center; float ld_radius; float ld_angle; float ld_alpha; float ld_pad0; float ld_pad1; float ld_pad2; };
QuadOut lidarVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid] * ld_radius;
    QuadOut o; o.pos = toClip(ld_center + q); o.p = q; return o;
}
float4 lidarFS(QuadOut i) : SV_Target {
    float r = length(i.p) / ld_radius;
    if (r > 1) discard;
    float a = atan2(i.p.y, i.p.x) - ld_angle;
    a = fmod(-a + 62.83185 * 4, 6.283185);           // radians behind the beam
    float tail = exp(-a * 2.4) * .26;
    float line_ = exp(-a * a * 1800.0) * .55;
    float rings = (smoothstep(.012, 0.0, abs(frac(r * 9.0) - .5) / 9.0)) * .05 * exp(-a * 1.2);
    float fall = pow(1 - r, .35);
    float k = (tail + line_ + rings) * fall * ld_alpha;
    float3 c = float3(.32, .86, 1.0);
    return float4(c * k, k * .55);
}

// ---------- end of run: the whole picture fades to show the real desktop ----------
float4 coverVS(uint vid : SV_VertexID) : SV_Position { return float4(kQuad[vid], 0, 1); }
float4 coverFS(float4 p : SV_Position) : SV_Target { return float4(0, 0, 0, 0); }

// ---------- the cat: designed like the robot, a soft matte object rather than an imitation of fur ----------
cbuffer CatU : register(b0) {
    float2 cu_center; float2 cu_half;
    float4 cu_spine[4];      // x, y, radius
    float4 cu_head;          // x, y, radius
    float2 cu_headDir; float2 cu_shadowOffset;
    float4 cu_tail[9];
    float4 cu_paws[8];
    float4 cu_base; float4 cu_stripe; float4 cu_belly;
    float cu_whitePaws; float cu_pattern; float cu_alpha; float cu_eyesOpen;
    float cu_earL; float cu_earR; float cu_pad0; float cu_pad1;
};

float catSmin(float a, float b, float k) { float h = saturate(0.5 + 0.5 * (b - a) / k); return lerp(b, a, h) - k * h * (1 - h); }
float catCone(float2 p, float2 a, float2 b, float ra, float rb) {
    float2 ba = b - a; float h = saturate(dot(p - a, ba) / max(dot(ba, ba), 1e-3));
    return length(p - a - ba * h) - lerp(ra, rb, h);
}
float catHash(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float catNoise(float2 p) {
    float2 i = floor(p), f = frac(p); f = f * f * (3 - 2 * f);
    return lerp(lerp(catHash(i), catHash(i + float2(1, 0)), f.x), lerp(catHash(i + float2(0, 1)), catHash(i + float2(1, 1)), f.x), f.y);
}
float catTri(float2 p, float2 a, float2 b, float2 c) {
    float2 e0 = b - a, e1 = c - b, e2 = a - c, v0 = p - a, v1 = p - b, v2 = p - c;
    float2 pq0 = v0 - e0 * saturate(dot(v0, e0) / dot(e0, e0));
    float2 pq1 = v1 - e1 * saturate(dot(v1, e1) / dot(e1, e1));
    float2 pq2 = v2 - e2 * saturate(dot(v2, e2) / dot(e2, e2));
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    float2 d = min(min(float2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)), float2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))), float2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}

struct CatParts { float body, head, skull, ear, earInner, tail, paw, sock, leg, torso, all; };

CatParts catMap(float2 p) {
    CatParts c;
    float b = 1e5;
    [unroll] for (int i = 0; i < 3; i++) b = catSmin(b, catCone(p, cu_spine[i].xy, cu_spine[i + 1].xy, cu_spine[i].z, cu_spine[i + 1].z), 12);
    float t = 1e5;
    [unroll] for (int j = 0; j < 8; j++) t = catSmin(t, catCone(p, cu_tail[j].xy, cu_tail[j + 1].xy, cu_tail[j].z, cu_tail[j + 1].z), 7);
    float pw = 1e5, leg = 1e5, sock = 1e5;
    [unroll] for (int k = 0; k < 8; k++) if (cu_paws[k].z > 0) {
        if (cu_paws[k].w > 0.5) {
            // Not a foot: a shoulder or haunch, shaping the body's outline.
            b = catSmin(b, length(p - cu_paws[k].xy) - cu_paws[k].z, 14);
        } else {
            // A slim leg that comes out from under the body, ending in a slightly long foot.
            float2 joint = k < 2 ? cu_spine[2].xy : cu_spine[0].xy;
            float2 toe = normalize(cu_paws[k].xy - joint) * cu_paws[k].z * 0.45;
            pw = min(pw, catCone(p, cu_paws[k].xy - toe, cu_paws[k].xy + toe, cu_paws[k].z, cu_paws[k].z * 0.9));
            sock = min(sock, length(p - cu_paws[k].xy - toe * 0.9) - cu_paws[k].z);
            leg = min(leg, catCone(p, joint, cu_paws[k].xy, cu_paws[k].z * 1.2, cu_paws[k].z * 0.85));
        }
    }
    float2 hc = cu_head.xy, d = cu_headDir, s = float2(-d.y, d.x);
    float r = cu_head.z;
    float2 q = p - hc;
    float2 lq = float2(dot(q, d), dot(q, s)) / r;
    // A cat's skull from above: wide at the cheeks, tapering to a short muzzle.
    float taper = 1 + 0.42 * saturate(lq.x + 0.05) * saturate(lq.x + 0.05);
    float skull = (length(float2(lq.x * 0.90, lq.y * (0.97 * taper))) - 1) * r;
    float ear = 1e5, inner = 1e5;
    [unroll] for (int e = -1; e <= 1; e += 2) {
        float fk = float(e);
        float tw = e < 0 ? cu_earL : cu_earR;
        // Upright, slightly forward, set wide: small enough to feel like a cat, not a mascot.
        float2 tip = hc + (d * (-0.30 + tw * 0.26) + s * fk * (1.30 - tw * 0.1)) * r;
        float2 a = hc + (d * 0.16 + s * fk * 0.70) * r, b2 = hc + (-d * 0.68 + s * fk * 0.42) * r;
        ear = min(ear, catTri(p, a, b2, tip) - 2.8);
        float2 ic = (a + b2 + tip) / 3;
        inner = min(inner, catTri(p, lerp(a, ic, 0.34), lerp(b2, ic, 0.34), lerp(tip, ic, 0.3)));
    }
    c.body = b; c.leg = leg; c.skull = skull; c.head = catSmin(skull, ear, 5); c.ear = ear; c.earInner = inner; c.tail = t; c.paw = pw; c.sock = sock;
    float all_ = catSmin(b, c.head, 11);       // a neck, rather than a ball resting on a body
    all_ = catSmin(all_, t, 6);
    c.torso = all_;
    c.all = catSmin(all_, min(leg, pw), 3);
    return c;
}

float catDome(float d, float r) { float e = saturate(-d / r); return r * sqrt(1 - (1 - e) * (1 - e)); }

float catHeight(float2 p) {
    CatParts c = catMap(p);
    // One continuous form with soft swellings added on top, so no part has a seam where it joins.
    float h = catDome(c.torso, 30) * 0.9;
    h += 4 * saturate(-c.body / 18);
    // Legs are their own low forms, which the body sits over.
    h = max(h, catDome(min(c.leg, c.paw), 8) * 0.85 + 1.2 * saturate(-c.paw / 6));
    float2 q = p - cu_head.xy, d = cu_headDir, s = float2(-d.y, d.x);
    float2 lq = float2(dot(q, d), dot(q, s)) / cu_head.z;
    float skullBump = saturate(-c.skull / (cu_head.z * 0.5));
    h += skullBump * skullBump * (3 - 2 * skullBump) * 9;
    h += skullBump * 2.6 * exp(-(lq.y * lq.y * 8 + (lq.x - 0.55) * (lq.x - 0.55) * 5));
    h += skullBump * 1.5 * exp(-((abs(lq.y) - 0.4) * (abs(lq.y) - 0.4) * 16 + (lq.x - 0.12) * (lq.x - 0.12) * 14));
    // Ears: raised at the rim, cupped in the middle.
    float earBump = saturate(-c.ear / 4);
    // Where an ear crosses the shoulder it stays low, so it can't read as a fold in the neck.
    float overBody = 1 - 0.65 * saturate(-c.body / 10);
    h += earBump * earBump * (3 - 2 * earBump) * 4 * (1 - skullBump) * overBody;
    h -= 2.2 * saturate(-c.earInner / 3.5) * (1 - skullBump) * overBody;
    return h;
}

QuadOut catVS(uint vid : SV_VertexID) {
    float2 q = kQuad[vid] * cu_half;
    QuadOut o; o.pos = toClip(cu_center + q); o.p = cu_center + q; return o;
}

float4 catFS(QuadOut i) : SV_Target {
    float2 p = i.p;
    CatParts c = catMap(p);
    if (c.all > 34 + 1.7 * length(cu_shadowOffset)) discard;
    float px = max(fwidth(p.x), 0.001);

    // Two-part shadow, built the same way as the robot's.
    float tight = 1 - smoothstep(-3.0, 8.0, catMap(p - float2(2, 3.5)).all);
    float wide = 1 - smoothstep(-16.0, 24.0, catMap(p - cu_shadowOffset * 1.7).all);
    float sh = 1 - (1 - tight * 0.40) * (1 - wide * 0.27);

    float edge = 1 - smoothstep(-px, px, c.all);
    if (edge <= 0 && sh <= 0.003) discard;

    const float E = 1.2;
    float hx = catHeight(p + float2(E, 0)) - catHeight(p - float2(E, 0));
    float hy = catHeight(p + float2(0, E)) - catHeight(p - float2(0, E));
    // Only a hint of nap: soft-touch, not fur.
    float grainX = catNoise(p * 2.4) - 0.5, grainY = catNoise(p * 2.4 + 37.0) - 0.5;
    float3 N = normalize(float3(-(hx / (2 * E)) * 0.72 + grainX * 0.05, -(hy / (2 * E)) * 0.72 + grainY * 0.05, 1));

    // Where we are along and across the spine, for markings that follow the body.
    float along = 0, across = 1e5, soFar = 0, radiusHere = 40, flank = 1;
    [unroll] for (int k = 0; k < 3; k++) {
        float2 a = cu_spine[k].xy, ba = cu_spine[k + 1].xy - a; float l = max(length(ba), 1e-3);
        float h = saturate(dot(p - a, ba) / (l * l));
        float d = length(p - a - ba * h);
        if (d < across) {
            across = d; along = soFar + h * l; radiusHere = lerp(cu_spine[k].z, cu_spine[k + 1].z, h);
            flank = ba.x * (p.y - a.y) - ba.y * (p.x - a.x) >= 0 ? 1 : -1;
        }
        soFar += l;
    }
    float side = saturate(across / max(radiusHere, 1.0f));

    // Short coat: tone follows the body, and fine streaks run along it.
    float2 hairUV = float2(along * 0.55, across * 3.1);
    float hair = (catNoise(hairUV) - 0.5) + 0.5 * (catNoise(hairUV * 2.3 + 11.0) - 0.5);
    float3 col = cu_base.rgb;
    int pat = int(cu_pattern + 0.5);
    if (c.body < 0 || c.paw < 0 || c.leg < 0) {
        // Natural countershading: darker down the spine, paler on the flanks.
        col *= lerp(0.86, 1.08, smoothstep(0.1, 0.95, side));
        if (pat == 1) {
            // Mackerel tabby: narrow, soft-edged bars that wander and fade out towards the belly.
            float warpN = (catNoise(p * 0.055) - 0.5) * 11.0;
            float v = along + side * side * 5 + warpN + flank * 9.0;
            float wave = 0.5 + 0.5 * sin(v * 0.40 + 1.8 * catNoise(float2(along * 0.045, flank * 7.0)));
            float broken = smoothstep(0.28, 0.52, catNoise(float2(along * 0.09 + flank * 13.0, side * 3.2)));
            // Markings stop before the spine ends, where its distance field would turn them into rings.
            float onSpine = smoothstep(6.0, 22.0, along) * (1 - smoothstep(soFar - 8, soFar + 2, along));
            float bars = smoothstep(0.62, 0.94, wave) * (1 - smoothstep(0.55, 0.98, side)) * smoothstep(0.1, 0.28, side) * onSpine * broken;
            col = lerp(col, cu_stripe.rgb, bars * 0.58);
            float dorsal = (1 - smoothstep(0.02, 0.16, side)) * onSpine;
            col = lerp(col, cu_stripe.rgb, dorsal * 0.5);
        }
        col *= 1 + hair * 0.04 + (catNoise(p * 0.11) - 0.5) * 0.045;
    }
    if (c.tail < 0 && c.body >= 0) {
        float fromTip = length(p - cu_tail[8].xy);
        if (pat == 1) {
            float wave = 0.5 + 0.5 * sin(fromTip * 0.27);
            col = lerp(col, cu_stripe.rgb, smoothstep(0.55, 0.95, wave) * 0.75);
            col = lerp(col, cu_stripe.rgb, (1 - smoothstep(8.0, 20.0, fromTip)) * 0.8);
        }
        if (pat == 2) col = lerp(col, cu_belly.rgb, 1 - smoothstep(7.0, 15.0, fromTip));
    }
    if (c.head >= 0 && c.body >= 0) col = lerp(col, cu_belly.rgb, cu_whitePaws * 0.9 * (1 - smoothstep(-2.5, 1.5, c.sock)));

    // The face.
    float2 q = p - cu_head.xy, d = cu_headDir, s = float2(-d.y, d.x);
    float2 lq = float2(dot(q, d), dot(q, s)) / cu_head.z;
    if (c.head < 0) {
        col = cu_base.rgb;
        col *= lerp(0.9, 1.04, smoothstep(0.1, 1.0, abs(lq.y)));
        col *= 1 + (catNoise(float2(lq.x * 9, lq.y * 22)) - 0.5) * 0.06;
        if (pat == 1) {
            // The tabby's forehead lines, soft and fine.
            float lines = 0;
            [unroll] for (int k2 = -1; k2 <= 1; k2++) {
                float cx = float(k2) * (0.14 + 0.09 * saturate(-lq.x));
                float along2 = smoothstep(-0.95, -0.72, lq.x) * (1 - smoothstep(-0.1, 0.2, lq.x));
                lines = max(lines, (1 - smoothstep(0.018, 0.075, abs(lq.y - cx))) * along2);
            }
            col = lerp(col, cu_stripe.rgb, lines * 0.78);
        }
        // Muzzle fades in rather than having an edge.
        float muz = length(float2((lq.x - 0.92) * 1.5, lq.y * 1.75));
        float muzzle = 1 - smoothstep(0.2, 0.62, muz);
        if (pat == 2) {
            float blaze = (1 - smoothstep(0.0, 0.11, abs(lq.y) - (0.006 + 0.17 * pow(saturate((lq.x - 0.1) * 1.05), 1.8)))) * smoothstep(-0.12, 0.28, lq.x);
            muzzle = max(muzzle, blaze);
        }
        col = lerp(col, cu_belly.rgb, muzzle * (pat == 2 ? 0.92 : 0.72));
        if (c.earInner < 0 && c.skull >= 0) {
            float deep = saturate(-c.earInner / 3.5);
            col = lerp(col, cu_base.rgb * 0.62 + float3(0.20, 0.12, 0.11), 0.85 * deep);
        }
    }

    float ao = 1;
    // The body shades the legs it stands over.
    if (c.torso >= 0 && min(c.leg, c.paw) < 0) ao *= lerp(0.74, 1.0, smoothstep(0.0, 7.0, c.torso));
    // Head and tail sit on the body and shade it softly.
    if (c.head >= 0 && c.body < 0) ao *= 1 - 0.20 * (1 - smoothstep(-6.0, 22.0, catMap(p - float2(2, 5)).skull));
    // Soft-touch, not plastic: the same light as the robot, but with a velvety sheen at the edges.
    float3 L = normalize(float3(-.46, -.62, .64));
    float diff = saturate(dot(N, L) * .72 + .28);
    float sky = .52 + .48 * N.z;
    float3 lit = col * (diff * float3(1.02, 1, .97) * .86 + sky * float3(.36, .38, .42)) * ao;
    float rim = pow(1 - saturate(N.z), 2.2);
    float lum = dot(col, float3(0.3, 0.59, 0.11));
    // Dark coats need more sheen, or their shape disappears.
    lit += lerp(col, float3(1, 1, 1), 0.25 + 0.25 * (1 - lum)) * rim * (0.17 + 0.42 * (1 - lum) * (1 - lum));
    float3 H = normalize(L + float3(0, 0, 1));
    lit += pow(saturate(dot(N, H)), 12.0) * (0.04 + 0.075 * (1 - lum));

    if (c.head < 0) {
        // Seen from above, you only catch the top of a cat's eyes: two narrow, slanted glints.
        [unroll] for (int k3 = -1; k3 <= 1; k3 += 2) {
            float fk = float(k3);
            float2 c0 = float2(0.36, fk * 0.42);
            float2 r0 = lq - c0;
            float ang = fk * 0.5, ca = cos(ang), sa = sin(ang);
            float2 e = float2(ca * r0.x - sa * r0.y, sa * r0.x + ca * r0.y) / float2(0.052, 0.135);
            if (cu_eyesOpen > 0.5) {
                float eye = 1 - smoothstep(0.82, 1.12, length(e));
                lit = lerp(lit, float3(0.05, 0.04, 0.035), eye * 0.92);
                float glint = 1 - smoothstep(0.08, 0.3, length(e - float2(0.1, -0.3)));
                lit = lerp(lit, float3(0.75, 0.75, 0.75), glint * eye * 0.45);
            } else {
                float eye = 1 - smoothstep(0.35, 0.8, abs(e.x) + e.y * e.y * 0.4);
                lit = lerp(lit, lit * 0.55, eye * (1 - smoothstep(0.85, 1.1, abs(e.y))));
            }
        }
        float2 nq = float2((lq.x - 1.02) / 0.035, lq.y / 0.06);
        lit = lerp(lit, float3(0.46, 0.31, 0.29), 1 - smoothstep(0.7, 1.15, length(nq)));
    }
    // Whiskers: fine, short and nearly invisible until you look.
    float wh = 0;
    [unroll] for (int k4 = -1; k4 <= 1; k4 += 2) [unroll] for (int w = 0; w < 2; w++) {
        float fw = float(w) - 0.5;
        float2 a = float2(0.72 + fw * 0.08, float(k4) * 0.34), b = a + float2(fw * 0.34 - 0.08, float(k4) * 0.74);
        float2 pa = lq - a, ba = b - a; float h = saturate(dot(pa, ba) / dot(ba, ba));
        float dw = length(pa - ba * h);
        wh = max(wh, (1 - smoothstep(0.004, 0.014, dw)) * (1 - h));
    }

    float a = edge * cu_alpha;
    float3 outCol = lit * a;
    float wa = wh * cu_alpha * 0.32;
    outCol = outCol * (1 - wa) + float3(0.93, 0.93, 0.93) * wa;
    float alphaOut = max(a, wa);
    float shadow = sh * cu_alpha * (1 - alphaOut);
    return float4(outCol, alphaOut + shadow);
}
