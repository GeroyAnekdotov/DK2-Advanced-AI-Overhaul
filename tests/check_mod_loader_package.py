"""Packs and checks the package of AAO for the Flame Mod Loader. Starts no game and shows no window.

    python -I -B tests/check_mod_loader_package.py --tree <package folder> --package <archive> --standalone <build>
                                                   --project <project> --work <folder made anew>
    python -I -B tests/check_mod_loader_package.py --module <aao.dll>     the checks of point 2 alone, writes nothing

tools/Build-ModLoaderPackage.ps1 runs both. With --tree the archive is made of that folder first; every check reads the
finished archive. Writes only the archive and below --work. Exit code 1 when a check fails.

1. The files: exactly those the package is made of; the launcher, the configuration checker, the supplied
   configurations and the texts are those of the standalone build, byte for byte; no file of the game or of the DK2
   World Editor.
2. The module: 32-bit, exports its descriptor and the functions it claims, each with code of its own, needs Flame and the game's DLL and no
   runtime library, holds the version of AAO and no folder of this computer.
3. The mod as the Mod Manager lays it out in a game folder of stand-in files, with the program started as its
   configurator: which files it reads and writes, what it leaves for the start of the game.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

PROFILES = ('Normal', 'Easy', 'Hard', 'MyKeeper')
ART = ('aao_app_256', 'aao_app_64', 'aao_launch_64', 'aao_easy_64', 'aao_hard_64', 'aao_mykeeper_64')
CLAIMS = ('?tick@MyComputerPlayer@dk2@@', '?Button_addAiPlayer@dk2@@', '?lobbyMapWasChanged@CFrontEndComponent@dk2@@',
          '?fun_441B00@CBridge@dk2@@', '?handle138@GameActionHandler@dk2@@', 'createScrimishGame')
results = []


def check(what, ok, seen=''):
    results.append(bool(ok))
    print(('ok      ' if ok else 'FAILED  ') + what + ('' if ok or seen == '' else f'\n        {seen}'))
    return bool(ok)


def pack(tree, archive):
    """One time stamp for every entry: the same content gives the same archive."""
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as package:
        for path in sorted(tree.rglob('*')):
            if path.is_file():
                entry = zipfile.ZipInfo(path.relative_to(tree).as_posix(), (2026, 1, 1, 0, 0, 0))
                entry.compress_type = zipfile.ZIP_DEFLATED
                package.writestr(entry, path.read_bytes())


def expected_files(standalone):
    """Name in the package -> the file of the standalone build it has to equal, or None for a text or the module."""
    files = {'mod.json': None, 'README.txt': None, 'THIRD_PARTY_NOTICES.txt': None, 'modules/aao.dll': None,
             'game/AAO/AAO_Behavior.native-equivalent.toml': 'AAO_Behavior.native-equivalent.toml',
             'configurator/Advanced_AI_Overhaul.exe': 'Advanced_AI_Overhaul.exe',
             'configurator/aao_config_check.exe': 'aao_config_check.exe'}
    for profile in PROFILES:
        files[f'game/AAO/AAO_Behavior_{profile}.default.toml'] = f'AAO_Behavior_{profile}.default.toml'
    for name in ART:
        files[f'configurator/Launcher/art/{name}.png'] = f'Launcher/art/{name}.png'
    for path in sorted((standalone / 'Launcher/lang').iterdir()):
        files[f'configurator/Launcher/lang/{path.name}'] = f'Launcher/lang/{path.name}'
    return files


class Image:
    """The parts of a 32-bit DLL the checks ask for."""

    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        self.machine, count = struct.unpack_from('<HH', data, pe + 4)
        size = struct.unpack_from('<H', data, pe + 20)[0]
        self.directories = pe + 24 + 96
        self.sections = [struct.unpack_from('<IIII', data, pe + 24 + size + 40 * n + 8) for n in range(count)]
        self.section_flags = [struct.unpack_from('<I', data, pe + 24 + size + 40 * n + 36)[0] for n in range(count)]

    def at(self, rva):
        for virtual, address, raw, offset in self.sections:
            if address <= rva < address + max(virtual, raw):
                return rva - address + offset
        raise ValueError(hex(rva))

    def text(self, rva):
        start = self.at(rva)
        return self.data[start:self.data.index(b'\0', start)].decode('latin-1')

    def exported(self):
        """Name -> address of every named export."""
        table = self.at(struct.unpack_from('<I', self.data, self.directories)[0])
        slots, count, functions, names, ordinals = struct.unpack_from('<IIIII', self.data, table + 20)
        addresses = struct.unpack_from(f'<{slots}I', self.data, self.at(functions))
        return {self.text(name): addresses[slot] for name, slot in
                zip(struct.unpack_from(f'<{count}I', self.data, self.at(names)),
                    struct.unpack_from(f'<{count}H', self.data, self.at(ordinals)))}

    def exports(self):
        return list(self.exported())

    def is_code(self, rva):
        return any(address <= rva < address + max(virtual, raw) and flags & 0x20000000
                   for (virtual, address, raw, _), flags in zip(self.sections, self.section_flags))

    def import_jumps(self):
        """The exported functions that are only a jump through an import (FF 25), also behind direct jumps (E9).

        The loader points the game's function, and this import with it, to the export of the module. Such an export then
        jumps to itself for ever: the game hangs at the first call (0047B590 in the module of 0.9.9)."""
        found = []
        for name, rva in self.exported().items():
            for _ in range(8):
                if not self.is_code(rva):
                    break
                code = self.data[self.at(rva):][:6]
                if code[:2] == b'\xFF\x25':
                    found.append(name)
                    break
                if code[:1] != b'\xE9':
                    break
                rva += 5 + struct.unpack_from('<i', code, 1)[0]
        return found

    def imports(self):
        entry, found = self.at(struct.unpack_from('<I', self.data, self.directories + 8)[0]), []
        while (name := struct.unpack_from('<I', self.data, entry + 12)[0]):
            found.append(self.text(name))
            entry += 20
        return found


def private_text(data, project):
    """Folders and accounts of this computer in a file, as plain text or UTF-16. toml++ records its own source name."""
    words = [str(project), project.as_posix(), str(Path.home()), Path.home().as_posix(), project.parent.name]
    pattern = re.compile('|'.join(re.escape(word) for word in words), re.I)
    found = set()
    for text in (data.decode('latin-1'), data.decode('utf-16-le', 'replace'), data[1:].decode('utf-16-le', 'replace')):
        found |= {text[max(0, m.start() - 20):m.end() + 60].split('\0')[0] for m in pattern.finditer(text)}
    return sorted(found)


def check_files(files, standalone, project, version, loader):
    wanted = expected_files(standalone)
    check(f'the package holds exactly its {len(wanted)} files', set(files) == set(wanted), sorted(set(files) ^ set(wanted)))
    differing = [name for name, source in wanted.items()
                 if source and files.get(name) != (standalone / source).read_bytes()]
    check('the launcher, the checker and the configurations are those of the standalone build', not differing, differing)
    mod = json.loads(files['mod.json'].decode('utf-8'))
    check('mod.json names AAO, its version and the loader', (mod['id'], mod['version'], mod['loader']) == ('aao', version, loader), mod)
    check('mod.json names the configurator of the package', mod['configurator']['entrypoint'] in files)
    texts = [name for name in ('mod.json', 'README.txt', 'THIRD_PARTY_NOTICES.txt') if re.search(rb'@[A-Z_]+@', files[name])]
    check('no text keeps a placeholder', not texts, texts)
    check('the README names both versions', version.encode() in files['README.txt'] and loader.encode() in files['README.txt'])
    named = {name: private_text(data, project) for name, data in files.items()}
    named = {name: found for name, found in named.items() if found}
    check('no file names a folder or an account of this computer', not named, named)
    # The game and the World Editor, when they are on this computer.
    foreign = {}
    original = project.parent / 'DK2_Original'
    if original.is_dir():
        for path in original.rglob('*'):
            if path.is_file() and 64 <= path.stat().st_size <= 8 << 20:
                foreign.setdefault(path.stat().st_size, []).append(path)
    same = [f'{name} = {path.relative_to(original)}' for name, data in files.items()
            for path in foreign.get(len(data), []) if path.read_bytes() == data]
    check(f'no file of the game or of its editor ({sum(map(len, foreign.values()))} compared)', foreign and not same,
          same or 'the original game was not found to compare with')


def check_module(data, version):
    image = Image(data)
    exports, imports = image.exports(), image.imports()
    check('the module is a 32-bit DLL', image.machine == 0x14C, hex(image.machine))
    check('it exports its descriptor', 'flame_module' in [name.lstrip('_') for name in exports], exports)
    missing = [claim for claim in CLAIMS if not any(claim in name for name in exports)]
    check('it exports the functions of the game it claims', not missing, f'missing {missing}; exports {exports}')
    jumps = image.import_jumps()
    check('every function it exports is its own code, none a jump to an import', not jumps, ', '.join(jumps))
    needed = {name.lower() for name in imports}
    check('it runs on Flame and the game', {'flame.dll', 'dkii.dll'} <= needed, sorted(needed))
    runtime = [name for name in needed if re.match(r'(msvcp|vcruntime|ucrtbase|api-ms-win-crt)', name)]
    check('it needs no runtime library beside it', not runtime, runtime)
    check('it holds the version of AAO', version.encode() + b'\0' in data)


def snapshot(folder):
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in folder.rglob('*') if p.is_file()}


def check_configurator(archive, work, version):
    game = work / 'game'
    mod, settings = game / 'flame/manager/mods/aao', game / 'flame/settings/aao'
    with zipfile.ZipFile(archive) as package:
        package.extractall(mod)
    # The game as the Mod Manager leaves it with the mod enabled: stand-ins for the files only their presence counts of.
    for name in ('DKII-DX.exe', 'PATCH.dll', 'flame/Flame.dll', 'flame/DKII.dll', 'Data/FrontEnd.WAD', 'flame/modules/aao.dll'):
        (game / name).parent.mkdir(parents=True, exist_ok=True)
        (game / name).write_bytes(b'stand-in')
    shutil.copytree(mod / 'game/AAO', game / 'AAO')
    settings.mkdir(parents=True)
    before = snapshot(game)
    program = mod / 'configurator/Advanced_AI_Overhaul.exe'
    plain = {key: value for key, value in os.environ.items() if not key.startswith(('FLAME_', 'DK2_AAO_'))}
    told = dict(plain, FLAME_MOD_ID='aao', FLAME_MOD_VERSION=version, FLAME_MOD_FOLDER=str(mod),
                FLAME_MOD_SETTINGS=str(settings), FLAME_GAME_FOLDER=str(game))

    def run(*arguments, env=told):
        return subprocess.run([program, *arguments], env=env, cwd=program.parent, timeout=120).returncode

    normal = settings / 'AAO_Behavior_Normal.toml'
    check('configurator: the settings are valid', run('--self-check') == 0)
    supplied = (mod / 'game/AAO/AAO_Behavior_Normal.default.toml').read_bytes()
    check("configurator: the player's file begins as the supplied default", normal.is_file() and normal.read_bytes() == supplied)
    found = re.search(rb'(?ms)^\[(\w+)\][^\[]*?^(\w+) = (\d+)', supplied)
    key, old = f'{found[1].decode()}.{found[2].decode()}', int(found[3])
    saved = run('--set', f'{key}={old + 1}', '--self-check', '--save') == 0
    check(f'configurator: a changed setting is saved ({key} = {old + 1})',
          saved and re.search(rf'(?m)^{found[2].decode()} = {old + 1}\b'.encode(), normal.read_bytes()))
    check('configurator: the file before it is a backup',
          len(list((settings / 'AAO_Config_Backups').glob('AAO_Behavior_Normal.*.toml'))) == 1)
    kept = normal.read_bytes()
    check('configurator: an invalid value is not saved',
          run('--set', f'{key}=999999999', '--self-check', '--save') != 0 and normal.read_bytes() == kept)

    plan = work / 'plan.txt'
    code = run('--launch-plan', plan)
    text = plan.read_text(encoding='utf-8') if plan.is_file() else ''
    check('configurator: it leaves the start of the game to the Mod Manager',
          code == 0 and 'The Flame Mod Manager starts the game' in text and 'DKII-DX' not in text, text)
    start = settings / 'AAO_Start.txt'
    lines = [line for line in start.read_text(encoding='utf-8').splitlines() if line and line[0] != '#']
    check('configurator: normal play is what it leaves for a start', 'DK2_AAO_SEED=RANDOM' in lines
          and not any(line.startswith('DK2_AAO_DIAGNOSTICS_LEVEL') for line in lines), lines)
    with (settings / 'AAO_ConfigManager.ini').open('a', newline='') as ini:
        ini.write('launch.testing=1\r\nlaunch.observer=PLAYER\r\nlaunch.behavior=NATIVE\r\ndeveloper=1\r\n')
    run('--self-check')
    lines = start.read_text(encoding='utf-8').splitlines()
    check('configurator: the test options reach the module, without a path of this computer',
          'DK2_AAO_OBSERVER=PLAYER' in lines and 'DK2_AAO_DIAGNOSTICS_LEVEL=STANDARD' in lines
          and 'DK2_AAO_BEHAVIOR=AAO\\AAO_Behavior.native-equivalent.toml' in lines and not any(':\\' in line for line in lines), lines)
    check('configurator: started by hand it edits the same files',
          run('--launch-plan', plan, env=plain) == 0 and f'Installation: {settings}' in plan.read_text(encoding='utf-8'))
    changed = sorted(name for name, value in snapshot(game).items() if before.get(name) != value)
    check('configurator: it writes only into the settings folder', all(name.startswith('flame/settings/aao/') for name in changed), changed)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--tree', type=Path)
    parser.add_argument('--module', type=Path)
    for name in ('--package', '--standalone', '--project', '--work'):
        parser.add_argument(name, type=Path, required='--module' not in sys.argv)
    args = parser.parse_args()
    if args.module:
        check_module(args.module.read_bytes(), (Path(__file__).resolve().parents[1] / 'VERSION').read_text(encoding='utf-8').strip())
        print(f'{len(results)} checks, {results.count(False)} failed')
        return 1 if False in results else 0
    archive, standalone, project, work = (path.resolve() for path in (args.package, args.standalone, args.project, args.work))
    version = (project / 'VERSION').read_text(encoding='utf-8').strip()
    loader = json.loads((project / 'mod-loader/loader.json').read_text(encoding='utf-8'))['version']
    if args.tree:
        pack(args.tree.resolve(), archive)
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    check('the archive names its version and the loader', archive.name == f'AAO-{version}-FlameModLoader-{loader}.zip', archive.name)
    with zipfile.ZipFile(archive) as package:
        files = {entry.filename: package.read(entry) for entry in package.infolist() if not entry.is_dir()}
    check_files(files, standalone, project, version, loader)
    check_module(files['modules/aao.dll'], version)
    check_configurator(archive, work, version)
    print(f'{len(results)} checks, {results.count(False)} failed')
    return 1 if False in results else 0


if __name__ == '__main__':
    sys.exit(main())
