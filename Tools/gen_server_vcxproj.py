# gen_server_vcxproj.py - writes OpenSOWServer/OpenSOWServer.vcxproj (+ .filters) from OpenSOW.vcxproj.
# The dedicated server compiles the whole game except Game/Main.cpp, plus OpenSOWServer.cpp.
# Run it again after adding or removing game files:  python Tools/gen_server_vcxproj.py
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER_GUID = '{1154064a-2601-41fa-9dd3-f261773a404a}'   # as in OpenSOW.sln
DROP = {'Game\\Main.cpp', 'OpenSOW.rc', 'LauncherBcg.jpg'}
ITEM_TAGS = 'ClCompile|ClInclude|None|ResourceCompile|Image'


def read(name):
    with open(os.path.join(ROOT, name), encoding='utf-8-sig', newline='') as f:
        return f.read().replace('\r\n', '\n')


def write(name, text):
    with open(os.path.join(ROOT, name), 'w', encoding='utf-8', newline='') as f:
        f.write(text.replace('\n', '\r\n'))


def drop_items(text):
    # removes <Tag Include="x" /> and <Tag Include="x">...</Tag> for the dropped files and all <None>
    def gone(tag, inc):
        return inc in DROP or tag == 'None'
    text = re.sub(r'[ \t]*<(%s) Include="([^"]+)" />\n' % ITEM_TAGS,
                  lambda m: '' if gone(m.group(1), m.group(2)) else m.group(0), text)
    text = re.sub(r'[ \t]*<(%s) Include="([^"]+)">.*?</\1>\n' % ITEM_TAGS,
                  lambda m: '' if gone(m.group(1), m.group(2)) else m.group(0), text, flags=re.S)
    return re.sub(r'[ \t]*<ItemGroup>\s*</ItemGroup>\n', '', text)


def up_paths(text):
    # project files live one folder down: every source path gets ..\
    text = re.sub(r'<(%s) Include="' % ITEM_TAGS, lambda m: m.group(0) + '..\\', text)
    for d in ('AdditionalIncludeDirectories', 'AdditionalLibraryDirectories'):
        def fix(m):
            parts = [p if (not p or p.startswith('$(') or p.startswith('%(') or ':' in p) else '..\\' + p
                     for p in m.group(2).split(';')]
            return m.group(1) + ';'.join(parts) + m.group(3)
        text = re.sub(r'(<%s>)([^<]*)(</%s>)' % (d, d), fix, text)
    return text


def add_server_source(text, item):
    marker = '  <ItemGroup>\n    <ClCompile Include='
    assert marker in text
    return text.replace(marker, '  <ItemGroup>\n' + item + '    <ClCompile Include=', 1)


proj = drop_items(read('OpenSOW.vcxproj'))
proj = re.sub(r'<ProjectGuid>[^<]*</ProjectGuid>', '<ProjectGuid>%s</ProjectGuid>' % SERVER_GUID, proj)
proj = proj.replace('<RootNamespace>OpenSOW</RootNamespace>', '<RootNamespace>OpenSOWServer</RootNamespace>')
proj = proj.replace('<SubSystem>Windows</SubSystem>', '<SubSystem>Console</SubSystem>')
proj = proj.replace('_WINDOWS;', '_CONSOLE;')
proj = add_server_source(up_paths(proj), '    <ClCompile Include="OpenSOWServer.cpp" />\n')
write('OpenSOWServer/OpenSOWServer.vcxproj', proj)

filt = up_paths(drop_items(read('OpenSOW.vcxproj.filters')))
filt = add_server_source(filt, '    <ClCompile Include="OpenSOWServer.cpp">\n      <Filter>Source Files</Filter>\n    </ClCompile>\n')
write('OpenSOWServer/OpenSOWServer.vcxproj.filters', filt)
print('OpenSOWServer project written')
