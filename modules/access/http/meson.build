#
# HTTP(S) lib
#
vlc_http_lib = static_library('vlc_http',
    files(
        'message.c',
        'resource.c',
        'file.c',
        'live.c',
        'hpack.c',
        'hpackenc.c',
        'h2frame.c',
        'h2output.c',
        'h2conn.c',
        'h1conn.c',
        'chunked.c',
        'tunnel.c',
        'connmgr.c',
        'ports.c',
	'outfile.c',
    ),
    dependencies: [threads_dep, socket_libs, libvlccore_dep],
    link_with: [vlc_libcompat],
    install: false,
    include_directories: [vlc_include_dirs],
)

#
# HTTP(S) module
#
vlc_modules += {
    'name' : 'https',
    'sources' : files('access.c'),
    'link_with' : [vlc_http_lib],
    'plugin_dir' : 'access',
}

#
# WebDAV browsing module
#
vlc_modules += {
    'name' : 'webdav',
    'sources' : files('../webdav.c'),
    'link_with' : [vlc_http_lib],
    'plugin_dir' : 'access',
}
