// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
// Copyright (C) 2018 numzero, Lobachevskiy Vitaliy <numzer0@yandex.ru>

#include "collector.h"
#include <stdexcept>
#include "log.h"
#include "client/mesh/mesh.h"
#include "client/render/atlas.h"
#include "client/media/texturesource.h"

void MeshCollector::append(TileSpec &tile, const scene::Vertex3D *vertices,
		u32 numVertices, const u16 *indices, u32 numIndices)
{
	for (int layernum = 0; layernum < MAX_TILE_LAYERS; layernum++) {
		TileLayer *layer = &tile.layers[layernum];
		if (layer->empty())
			continue;
		append(*layer, vertices, numVertices, indices, numIndices, layernum,
				tile.world_aligned);
	}
}

f32 clamp_uv_frac(f32 value) {
	if (value == 0.0f) return 0.0f;

	f32 iptr;
	f32 frac_part = std::modf(value, &iptr);

	if (frac_part < 0.0f)
		frac_part += 1.0f;

	if (frac_part == 0.0f)
		return 1.0f;

	return frac_part;
}

void MeshCollector::append(TileLayer &layer, const scene::Vertex3D *vertices,
		u32 numVertices, const u16 *indices, u32 numIndices, u8 layernum,
		bool use_scale)
{
	if (numVertices == 0) return;

	v2u32 tilePos, tileSize;

	auto atlas = pool ? pool->getAtlasByImage({layer.image, layer.anim_info}) : nullptr;
	bool use_atlas = atlas && (layer.material_flags & MATERIAL_FLAG_USE_ATLAS);
	if (use_atlas) {
		layer.texture = atlas->getTexture();
		auto tile = atlas->getTileByImage(layer.image);
		u8 frameThickness = atlas->getFrameThickness();
		tilePos = tile->pos + v2u32(frameThickness);
		tileSize = tile->size - 2 * v2u32(frameThickness);
	}
	else {
		layer.texture = single_texmgr->getTexture(layer.image, layer.anim_info).getTexture();
		if (layer.texture)
			tileSize = layer.texture->getSize();
	}

	PreMeshBuffer &p = findBuffer(layer, layernum, numVertices);

	f32 scale = 1.0f;
	if (use_scale)
		scale = 1.0f / layer.scale;

	u32 vertex_count = p.vertices.size();
	for (u32 i = 0; i < numVertices; i++) {
		f32 pack_r_f, pack_g_f, pack_b_f;

		// Pack the tile color as 24 bits in the red channel
		u32 pack_r = 0;
		pack_r |= ((u32)layer.color.getRed() << 24);
		pack_r |= ((u32)layer.color.getGreen() << 16);
		pack_r |= ((u32)layer.color.getBlue() << 8);

		pack_r |= ((u32)(layer.material_flags & MATERIAL_FLAG_CRACK) ? 1u : 0u);
		pack_r |= (use_atlas ? 2u : 0u);

		std::memcpy(&pack_r_f, &pack_r, sizeof(pack_r_f));

		auto uv = scale * vertices[i].TCoords;

		// Clamp the uvs to [0.0,1.0] range for atlas
		if (use_atlas) {
			uv.X = clamp_uv_frac(uv.X);
			uv.Y = clamp_uv_frac(uv.Y);
		}

		// Convert the uv coords to the pixel
		u32 relPosX = core::round32(uv.X * tileSize.X);
		u32 relPosY = core::round32(uv.Y * tileSize.Y);

		// Pack the crack frame pixel coords and crack flag in the green channel
		u32 pack_g = 0;
		pack_g |= (relPosX << 16);
		pack_g |= (u16)relPosY;

		std::memcpy(&pack_g_f, &pack_g, sizeof(pack_g_f));

		if (use_atlas) {
			// Convert the pixel coords from the tile space to the atlas one
			uv.X = tilePos.X + relPosX;
			uv.Y = tilePos.Y + relPosY;

			// Pack the tile width and height as 8-bit in the blue channel
			u32 pack_b = 0;
			pack_b |= (tileSize.X << 24);
			pack_b |= (tileSize.Y << 16 & 0xff0000u);

			std::memcpy(&pack_b_f, &pack_b, sizeof(pack_b_f));
		}

		v3f inAux = {pack_r_f, pack_g_f, pack_b_f};

		p.vertices.push_back({{vertices[i].Pos + offset, vertices[i].Normal,
			vertices[i].Color, uv}, inAux});
		bounding_radius_sq = std::max(bounding_radius_sq,
				(vertices[i].Pos - center_pos).getLengthSQ());
	}

	for (u32 i = 0; i < numIndices; i++)
		p.indices.push_back(indices[i] + vertex_count);
}

PreMeshBuffer &MeshCollector::findBuffer(
		const TileLayer &layer, u8 layernum, u32 numVertices)
{
	if (numVertices > U16_MAX)
		throw std::invalid_argument(
				"Mesh can't contain more than 65536 vertices");
	std::vector<PreMeshBuffer> &buffers = prebuffers[layernum];
	for (PreMeshBuffer &p : buffers)
		if (p.layer == layer && p.vertices.size() + numVertices <= U16_MAX)
			return p;
	buffers.emplace_back(layer);
	return buffers.back();
}
