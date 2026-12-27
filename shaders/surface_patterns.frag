#version 330 core
// Baked once at ground setup. Both maps are linear data. The road tile
// wraps in X/Z, the wall tile follows the tangent and clamps in height.
in vec2 uv;
uniform bool uWall;
out vec4 pattern;

float randomCell(vec2 p) {
    uvec2 cell = uvec2(ivec2(p));
    uint h = cell.x * 0xb5297a4du ^ cell.y * 0x68e31da4u;
    h = (h ^ (h >> 16)) * 0x7feb352du;
    h = (h ^ (h >> 15)) * 0x846ca68bu;
    return float(h ^ (h >> 16)) / 4294967296.;
}

float noiseAt(vec2 cells, vec2 phase) {
    vec2 p = uv * cells + phase;
    vec2 a = mod(floor(p), cells);
    vec2 b = mod(a + 1., cells);
    vec2 f = smoothstep(vec2(0.), vec2(1.), fract(p));
    return mix(mix(randomCell(a), randomCell(vec2(b.x,a.y)), f.x),
               mix(randomCell(vec2(a.x,b.y)), randomCell(b), f.x), f.y);
}

// Keep a signed outline and the lit stone value separate. Filtering the
// final colour directly would smear pebble silhouettes at walking height.
vec2 aggregate(vec2 p, float period, float density, float grit) {
    vec2 cell = mod(floor(p), period);
    float v = randomCell(cell);
    if (v > density) return vec2(.15, .13);
    float n = randomCell(cell + vec2(124,0));
    vec2 r = fract(p) - .5 + .28 * (vec2(n,fract(v*19.)) - .5);
    float angle = 6.28 * fract(n*14.);
    vec2 w = mat2(cos(angle),-sin(angle),sin(angle),cos(angle)) * r;
    w.y *= 1. + .95 * fract(n*27.);
    float d = max(max(abs(w.x),abs(w.y)), .74*abs(w.x) + .62*abs(w.y));
    float size = .119 + .219 * fract(n*12.);
    float light = smoothstep(-.05,.05,-r.y-.45*r.x);
    float rock = mix(.078,.34,n);
    if (fract(n*10.) > .61) rock = .155;
    return vec2(min(.15, d - size), rock*(.56+.73*light+.28*grit));
}

vec4 shoulder() {
    float drift = noiseAt(vec2(4), vec2(0));
    float breaks = noiseAt(vec2(15), vec2(2,7));
    float scallop = noiseAt(vec2(45), vec2(15,9));
    float grit = noiseAt(vec2(191), vec2(0));
    float patches = noiseAt(vec2(3), vec2(1.7,.3));
    float erosion = .43*(breaks-.5) + .28*(scallop-.5) + .18*(grit-.5) + .24*(drift-.5);
    float cover = smoothstep(.10,.74,.54*patches + .46*drift);
    float density = .58 + .4*cover + .14*scallop - .12*patches;
    // The middle grid is rotated 45 degrees and still tiles at both seams.
    vec2 rock = aggregate(35.*uv, 35., density*.63, grit);
    vec2 small = aggregate(62.*vec2(uv.x+uv.y,uv.y-uv.x), 62., density, grit);
    vec2 gritStone = aggregate(176.*uv, 176., density*.76, grit);
    if (small.x < rock.x) rock = small;
    if (gritStone.x < rock.x) rock = gritStone;
    return vec4(.5+erosion, cover, .5+2.6*rock.x, 1.84*rock.y);
}

vec4 foundation() {
    float h = 2.*uv.y - .5;
    float lo = noiseAt(vec2(8,3), vec2(1,0));
    float mid = noiseAt(vec2(26,11), vec2(17,2));
    float broken = noiseAt(vec2(96,34), vec2(4,6));
    float chips = noiseAt(vec2(248,70), vec2(0));
    float spores = noiseAt(vec2(656,188), vec2(0));
    float trickle = noiseAt(vec2(192,4), vec2(broken*.4));
    float dark = .42*lo + .33*mid + .15*broken + .10*trickle;
    float uneven = .32*(broken-.5) + .15*(chips-.5) + .132*(spores-.5);
    float seep = h-.50-1.05*(dark-.5)-uneven-.13*(trickle-.5);
    float mineral = (1.-smoothstep(-.01,.04,seep))*smoothstep(-.07,-.01,seep);
    float water = 1.-smoothstep(-.28,.25,seep);
    float grit = spores*.50+chips*.27+broken*.16;
    float clay = smoothstep(.60,.68,grit-.32*h+.18*water+.10*trickle);
    vec3 silt = mix(vec3(.084,.049,.024), vec3(.192,.128,.071), mid);
    float growth = noiseAt(vec2(4,2), vec2(.3,1));
    float rise = .048+1.15*(dark-.49)+uneven*.71+.053*(trickle-.5)+.39*(growth-.46);
    float moss = 1.-smoothstep(-.015,.026,h-rise);
    float tips = smoothstep(.67,.85,spores*.39+chips*.38+.23*broken);
    moss = max(moss,tips*(1.-smoothstep(.0,.14,h-rise)));
    vec3 lichen = mix(vec3(.022,.032,.011),vec3(.086,.114,.032),smoothstep(.13,.78,.26*lo+.5*chips+.33*spores));
    lichen *= .55+.79*spores+.31*trickle;
    // Linear overlay with remaining paint transmission in A. Scale the
    // dark RGB contribution before quantizing so moss retains its flecks.
    vec4 layer = vec4(0.,0.,0.,1.-.36*water*(.72+.7*trickle));
    layer = mix(layer,vec4(vec3(.38,.287,.192)*(.78+.36*spores),0.),.17*mineral);
    layer = mix(layer,vec4(silt*(.56+.8*chips),0.),.65*clay*(1.-smoothstep(.24,1.03,h)));
    layer = mix(layer,vec4(lichen,0.),.81*moss);
    return layer * vec4(4.,4.,4.,1.);
}

void main() {
    pattern = uWall ? foundation() : shoulder();
}
