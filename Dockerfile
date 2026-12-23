# Builds the three .nds files with nothing but Docker on the PC. In the folder with this file:
#
#   docker build --output build .
#
# BUILDING.md has the other ways, and how to compare the files with the ones on the releases page.
# SPDX-License-Identifier: MIT

# the official image of BlocksDS, the DS toolchain: the version that releases are built with, by its checksum
FROM skylyrac/blocksds:slim-v2.0.2@sha256:4beb24adee65fcf352df5c9740ddab752b675fca36868508f325645e6509adb2 AS build
RUN apt-get update && apt-get install -y --no-install-recommends python3
COPY . /dsmedic
WORKDIR /dsmedic
RUN make -j4

FROM scratch
COPY --from=build /dsmedic/build/*.nds /
