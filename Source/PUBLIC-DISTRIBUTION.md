# VO-VE 1.2.3 Distribution

Application source commit: 8595d68f3bda9ba1498793d90b23278b46cb93f0.
Build label: DJVU-20261231.

The uploaded packages are Windows Setup and Linux DEB, with SHA256SUMS.txt.
The application snapshot is in Source/ in this release tag's automatic ZIP and TAR.GZ archives.
The Source/ migration passed clean Windows/Linux builds in v0.2.20. Subsequent releases verify
the tagged source contents against the frozen build source; clean builds are repeated when
the export policy, build recipes or dependencies change. No custom sources.zip is uploaded.
Dependency sources and notices (only new uploads appear in this release's SHA256SUMS.txt):

- [VO-VE-0.2.13-dependency-sources.zip](https://github.com/dercar2/VO-VE/releases/download/v0.2.16/VO-VE-0.2.13-dependency-sources.zip)
  SHA-256: 15bb49efffa446a98c413b7554b50e445ba505a0472acf112e6ff96e62ca2a46
- [VO-VE-0.2.13-notices.zip](https://github.com/dercar2/VO-VE/releases/download/v0.2.16/VO-VE-0.2.13-notices.zip)
  SHA-256: da6972dcbd55266931e72fc4992fc395e4f531e033d9e3a1bf4254303db9d946
- [zstd-1.5.7.tar.gz](https://github.com/dercar2/VO-VE/releases/download/v1.1.3/zstd-1.5.7.tar.gz)
  SHA-256: eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3

The baseline ZIPs cover the unchanged components. The additional Zstd 1.5.7 archive contains
the upstream sources, decoder generator and license. The exact decoder and its BSD license are
in Source/third_party/zstd; see THIRD_PARTY_NOTES.md for the recipe. Use the application sources
for this release tag, not the supplement baseline.
The exact DjVuLibre 3.5.30 decoder sources and license are in Source/third_party/djvulibre;
the build adaptations are in Source/cmake/djvulibre.

Windows now also ships Qt 6.10.3 tls/qschannelbackend.dll, SHA-256 21F87B16F178FF625309D7CE6AE263B7DF320FBFC210F50D60667C8A4C9301AE.
It uses Windows Schannel and the system certificate store; OpenSSL DLLs are not added.
The exact plugin source is in qtbase-everywhere-src-6.10.3/src/plugins/tls/schannel within
the full Qt source archive already supplied. Qt's original notices cover this component.
Older runtime indexes observe the baseline DLL set; this paragraph records the added plugin.
Qt 6.10.3 imageformats/qgif.dll is also covered by those full qtbase sources and notices
(src/plugins/imageformats/gif). It adds no new framework dependency.

VO-VE-authored code is GPL-3.0-or-later. MuPDF is AGPL-3.0-or-later, not commercially licensed.
Third-party components retain their original licenses. The companion notices and exact dependency
sources are available through the pinned links above without requiring an account. Keep applicable notices
and corresponding-source delivery when redistributing. This is not a legal certification.

Start with BUILDING.md. This lean source snapshot excludes developer tests, benchmarks,
experimental interfaces, reports and tool caches, not production build definitions or licenses.
Compiler/toolchain and artwork authoring inputs are provisioned separately as described there.
Automatic tag archives also contain the public README files outside Source/.
Their compressed-byte hashes are verification evidence, not permanent uploaded-asset checksums.
