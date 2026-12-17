# Sub-projects

Dependencies that are not packaged separately.

Every sub-project in this directory is a Git subtree and can be
updated to match upstream.

## MS-Numpress

  - Original Repository: https://github.com/ms-numpress/ms-numpress
  - Peter's Maintained Fork: https://github.com/pjones/ms-numpress
  - License: http://www.apache.org/licenses/LICENSE-2.0

To update:

```
git subtree pull --squash --prefix=subprojects/msnumpress \
  https://github.com/pjones/ms-numpress.git pjones
```

## Reference implementation of std::generator proposal

Used only on macOS due to the missing `<generator>` header.

  - Original Repository: https://github.com/lewissbaker/generator
  - Peter's Fork: https://github.com/pjones/generator
  - License: Boost Software License - Version 1.0 - August 17th, 2003

To update:

```
git subtree pull --squash --prefix=subprojects/generator \
  https://github.com/pjones/generator.git main
```

Then update the version number in `subprojects/generator/meson.build`.
