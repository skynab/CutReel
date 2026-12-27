"""Make the synthetic demo footage the showcase captures use.

Everything is drawn by ffmpeg's own sources (geq, mandelbrot, aevalsrc), so
nothing in it needs a licence or a credit. Run from anywhere:

    python make_footage.py <output folder> [--preview]

--preview draws one frame of each shot as a PNG instead, to check the looks
quickly. Needs ffmpeg on PATH.
"""

import subprocess
import sys
from pathlib import Path

W, H, RATE, SECONDS = 1920, 1080, 25, 8


def geq(r, g, b):
    return f"geq=r='{r}':g='{g}':b='{b}'"


# Sunset over two layers of hills that drift at different speeds.
# 0: sky ramp, 1: distance to the sun, 2: far ridge, 3: near ridge.
SUNSET_SETUP = (
    "st(0,clip(Y/(H*0.66),0,1));"
    "st(1,hypot(X-W*0.63,Y-H*0.55));"
    "st(2,H*0.61+38*sin((X+T*22)/170)+22*sin((X+T*22)/63+1.7));"
    "st(3,H*0.75+55*sin((X+T*64)/260+0.4)+26*sin((X+T*64)/101+2.2));"
)


def sunset(near, far, sun, sky, glow):
    return (
        SUNSET_SETUP
        + f"if(gt(Y,ld(3)),{near},if(gt(Y,ld(2)),{far},"
        f"if(lt(ld(1),88),{sun},clip({sky}+{glow}*exp(-ld(1)/160),0,255))))"
    )


SUNSET = geq(
    sunset("34+40*(Y-ld(3))/H", "118+50*exp(-(Y-ld(2))/40)", "255", "40+215*pow(ld(0),1.25)", "120"),
    sunset("16+14*(Y-ld(3))/H", "52+40*exp(-(Y-ld(2))/40)", "236", "20+140*pow(ld(0),2.4)", "90"),
    sunset("40+10*(Y-ld(3))/H", "92+20*exp(-(Y-ld(2))/40)", "176", "88+40*sin(PI*ld(0))-30*ld(0)", "30"),
)

# A neon grid running to a striped sun.
# 0: rows below the horizon, 1: across-lines, 2: along-lines, 3: sun distance,
# 4: sun ramp, 5: sun stripe cut.
NEON_SETUP = (
    "st(0,Y-H*0.56);"
    "st(1,if(gt(ld(0),0),exp(-pow((0.5-abs(mod(2400/ld(0)+T*3.2,1)-0.5))*ld(0)*ld(0)/2400,2)/1.2)*clip(ld(0)/150,0,1),0));"
    "st(2,if(gt(ld(0),0),exp(-pow((0.5-abs(mod((X-W/2)/ld(0)*5+0.5,1)-0.5))*ld(0)/5,2)/1.0)*clip(ld(0)/110,0,1),0));"
    "st(3,hypot(X-W/2,Y-H*0.40));"
    "st(4,clip((Y-H*0.40+250)/500,0,1));"
    "st(5,lt(mod(Y-H*0.40,30),clip((Y-H*0.40)/250*16,0,30)));"
)


def neon(ground, line, sun_top, sun_bottom, sky_top, sky_bottom):
    return (
        NEON_SETUP
        + f"if(gt(ld(0),0),clip({ground}+{line}*max(ld(1),ld(2))+90*exp(-ld(0)/30),0,255),"
        f"if(lt(ld(3),250)*(1-ld(5)),{sun_top}+({sun_bottom}-{sun_top})*ld(4),"
        f"clip({sky_top}+({sky_bottom}-{sky_top})*Y/(H*0.56)+50*exp(-abs(ld(3)-250)/40),0,255)))"
    )


NEON = geq(
    neon("18", "255", "255", "255", "10", "110"),
    neon("2", "60", "222", "40", "4", "20"),
    neon("34", "215", "90", "150", "34", "120"),
)

# Aurora curtains over a treeline, with fixed stars.
# 0: curtain line, 1: curtain light, 2: ray pattern, 3: treeline, 4: star hash.
AURORA_SETUP = (
    "st(0,H*0.40+90*sin(X/310+T*0.45)+40*sin(X/120-T*0.7));"
    "st(1,if(gt(Y,ld(0)),exp(-pow((Y-ld(0))/26,2)),exp(-(ld(0)-Y)/170)));"
    "st(2,(0.5+0.5*sin(X/9+T*1.6+5*sin(X/170+T*0.3)))*(0.55+0.45*sin(X/37-T*0.9)));"
    "st(3,H*0.92+16*sin(X/240)-(1-abs(mod(X,24)/12-1))*(46+30*sin(X/53)*sin(X/131)));"
    "st(4,gt(mod(abs(sin(X*12.9898+Y*78.233)*43758.5453),1),0.9986));"
)


def aurora(sky_top, sky_bottom, curtain, crown, star, tree):
    return (
        AURORA_SETUP
        + f"if(gt(Y,ld(3)),{tree},clip({sky_top}+({sky_bottom}-{sky_top})*Y/H"
        f"+{curtain}*ld(1)*ld(2)+{crown}*ld(1)*ld(2)*clip((ld(0)-Y)/260,0,1)+{star}*ld(4),0,255))"
    )


AURORA = geq(
    aurora("4", "14", "40", "170", "210", "4"),
    aurora("8", "30", "250", "-120", "210", "7"),
    aurora("28", "62", "140", "60", "230", "11"),
)

# One chord a bar over a pulse: Am, F, C, G at 120 bpm.
CHORD = "floor(mod(t,16)/4)"


def chord_tone(a, f, c, g):
    return f"if(eq({CHORD},0),{a},if(eq({CHORD},1),{f},if(eq({CHORD},2),{c},{g})))"


ROOT = chord_tone(110, 87.31, 130.81, 98.0)
THIRD = chord_tone(130.81, 110, 164.81, 123.47)
FIFTH = chord_tone(164.81, 130.81, 196, 146.83)


def music(pan):
    pad = (
        f"0.10*sin(2*PI*{ROOT}*t)+0.07*sin(2*PI*{THIRD}*t*{pan})+0.07*sin(2*PI*{FIFTH}*t)"
        f"+0.05*sin(2*PI*2*{THIRD}*t)*(0.5+0.5*sin(2*PI*0.25*t))"
    )
    kick = "0.45*sin(2*PI*(48+90*exp(-mod(t,0.5)*30))*mod(t,0.5))*exp(-mod(t,0.5)*9)"
    arp = f"0.06*sin(2*PI*4*{ROOT}*pow(1.5,floor(mod(t*4,3)))*t)*exp(-mod(t,0.25)*14)"
    hat = "0.05*(random(0)*2-1)*exp(-mod(t+0.25,0.5)*45)"
    return f"{pad}+{kick}+{arp}+{hat}"


def clip_audio(noise_colour, cutoff, swell):
    return (
        f"anoisesrc=d={SECONDS}:c={noise_colour}:r=48000:a=0.5,lowpass=f={cutoff},"
        f"volume='0.35+0.3*sin(2*PI*t/{swell})':eval=frame,"
        f"afade=t=in:d=0.6,afade=t=out:st={SECONDS - 0.8}:d=0.8,pan=stereo|c0=c0|c1=c0"
    )


SHOTS = {
    "sunset_hills": (SUNSET, clip_audio("pink", 900, 4)),
    "neon_grid": (NEON, clip_audio("brown", 400, 1)),
    "fractal_zoom": (None, clip_audio("pink", 2500, 8)),
    "aurora": (AURORA, clip_audio("white", 1800, 2.6)),
}


def video_source(name, drawing):
    if drawing is None:
        return (
            f"mandelbrot=s={W}x{H}:r={RATE}:maxiter=1600:end_pts={SECONDS * RATE}:"
            "start_scale=2.4:end_scale=0.02:outer=normalized_iteration_count:inner=black"
        )
    return f"color=c=black:s={W}x{H}:r={RATE},format=rgb24,{drawing}"


def run(args):
    print("making", args[-1], flush=True)
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *args], check=True)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    preview = "--preview" in sys.argv
    only = [a for a in sys.argv[2:] if not a.startswith("--")]

    for name, (drawing, audio) in SHOTS.items():
        if only and name not in only:
            continue
        source = video_source(name, drawing)
        if preview:
            run(["-f", "lavfi", "-i", source, "-ss", "3", "-frames:v", "1", str(out / f"{name}.png")])
            continue
        run([
            "-f", "lavfi", "-i", source, "-f", "lavfi", "-i", audio, "-t", str(SECONDS),
            "-c:v", "libx264", "-preset", "slow", "-crf", "16", "-pix_fmt", "yuv420p",
            "-c:a", "aac", "-b:a", "192k", "-shortest", str(out / f"{name}.mp4"),
        ])

    if not preview and (not only or "music_bed" in only):
        left, right = music("1.0"), music("1.003")
        run([
            "-f", "lavfi", "-i", f"aevalsrc='{left}|{right}':s=48000:d={SECONDS * 4}",
            "-af", "afade=t=in:d=1,afade=t=out:st=29.5:d=2.5,alimiter=limit=0.9",
            "-c:a", "pcm_s16le", str(out / "music_bed.wav"),
        ])


if __name__ == "__main__":
    main()
