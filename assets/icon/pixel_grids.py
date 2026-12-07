"""Hand-placed pixel art for the 16 and 32 px app icons (issue #153), one character per pixel, '.' = transparent.

At these sizes a downscale of the artwork is mush, so both are drawn by hand in the artwork's colours: the red "4"
on a day-to-night sky over grass and soil, inside the light rounded frame. 32 was derived from the pixel-look
artwork (source/openA4-pixel-source.jpg) and cleaned by hand; 16 is the owner's pick of three drafts ("variant C").
Read by make_icons.py; edit the grids here and rerun it.
"""

PALETTE: dict[str, tuple[int, int, int] | None] = {
    ".": None,
    "F": (138, 146, 158),  # frame outer edge
    "f": (214, 220, 228),  # frame light
    "e": (186, 193, 203),  # frame inner bevel
    "l": (198, 202, 210),  # lower background (frame-grey interior, as in the base art)
    "N": (20, 28, 54),     # night sky
    "n": (48, 64, 98),     # night sky, lighter
    "m": (104, 130, 160),  # dusk
    "D": (176, 214, 236),  # day sky
    "*": (236, 240, 250),  # star
    "B": (112, 116, 132),  # building
    "b": (66, 72, 96),     # building, shaded
    "L": (186, 178, 150),  # building, lit beige
    "Y": (250, 206, 96),   # lit window
    "H": (255, 240, 90),   # headlight
    "h": (196, 206, 74),   # headlight glow on grass
    "G": (88, 156, 52),    # grass
    "g": (44, 100, 40),    # trees / dark grass
    "M": (122, 180, 74),   # light grass / hill
    "W": (78, 138, 200),   # river
    "w": (150, 196, 232),  # river highlight
    "S": (112, 70, 36),    # soil
    "s": (66, 38, 20),     # soil, dark edge
    "T": (34, 44, 84),     # train body
    "t": (150, 130, 100),  # rail ballast
    "R": (216, 34, 36),    # red "4"
    "r": (160, 18, 24),    # red shade
    "K": (36, 10, 12),     # outline of the "4"
    "k": (22, 22, 30),     # general dark outline
}

ICON32 = [
    "......FFFFFFFFFFFFFFFFFFFF......",
    "...FFFffffffffffffffffffffFFF...",
    "..FfffNNNNNNNnnmmDDDDDDDDDfffF..",
    ".FffNNNNNLNNNnnmmKKKKKDDDDDDffF.",
    ".FfNN*NNLLLNNnnmKKRRRKDDDDDDDfF.",
    ".FfNNNBNLLLN*nnKKRRRRKDDDDDDDfF.",
    "FfNNNBBBLYLNNnKKRRRRRKDDDDDDDDfF",
    "FfN*NBYBLLLNNKKRRRRRRKMDDDDDDDfF",
    "FfNNNBBBLYLBBKRRRKRRRKMMDDDDDDfF",
    "FfNNNBYBLLLBKKRRRKRRRKMMMDDDDDfF",
    "FfNbbBBBLLYKKRRRKGRRRKMMMMDDDDfF",
    "FfNbYBBYYLKKRRRKGGRRRKMMMWMDDDfF",
    "FfNbbYBBLKKRRRKGGGRRRKMMMWMMDDfF",
    "FfNbYBBBLKRRRKGGGGRRRKKKWwMgMDfF",
    "FfNTbBBBLKRRRRRRRRRRRRRKWMMggDfF",
    "FfNTYTBBLKRRRRRRRRRRRRRKGWGggDfF",
    "FfGbTTYTLKRRRRRRRRRRRRRKGWGGgGfF",
    "FfSSGGTTYKKKKKKKKKRRRKKKgGwGSSfF",
    "FfSSSSGGTTYTGGGGGKRRRKGGgGWSSSfF",
    "FfSSSSSSGGTTYTGGGKRRRKGgGSWSSSfF",
    "FfSSSSSSSSGGTTTTGKKKKKGSSSwSSSfF",
    "FfssSSSSSSSSGGTHGGGGGSSSSSWSssfF",
    "FfllssSSSSSSSSGGhGGSSSSSSSSsllfF",
    "FfllllssSSSSSSSSGSSSSSSSSsllllfF",
    "FfllllllssSSSSSSSSSSSSSsllllllfF",
    "FfllllllllssSSSSSSSSSsllllllllfF",
    ".FflllllllllssSSSSSssllllllllfF.",
    ".FflllllllllllssSssllllllllllfF.",
    ".FffllllllllllllslllllllllllffF.",
    "..FfffllllllllllllllllllllfffF..",
    "...FFFffffffffffffffffffffFFF...",
    "......FFFFFFFFFFFFFFFFFFFF......",
]

ICON16 = [
    "..FFFFFFFFFFFF..",
    ".FNNNNnmKKKKDDF.",
    "FNNNNNnKKRRKDDDF",
    "FN*NNNKKRRRKDDDF",
    "FNNNNKKRRRRKDDDF",
    "FNNNKKRRKRRKDDDF",
    "FNNKKRRKKRRKDDDF",
    "FNNKRRKKKRRKKDDF",
    "FNNKRRRRRRRRKDDF",
    "FNNKRRRRRRRRKDDF",
    "FNNKKKKKKRRKKDDF",
    "FGGGGGGGKRRKMMMF",
    "FSHHGGGGKKKKMSSF",
    "FsssSSSGGGSSSssF",
    ".FllsssSSSssslF.",
    "..FFFFFFFFFFFF..",
]
