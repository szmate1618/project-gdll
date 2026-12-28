"""The production detector uses a caller-selected mask and a fixed colour reference."""
import hashlib
import json
from pathlib import Path
from unittest.mock import patch
import unittest

import numpy as np
from scipy.spatial import cKDTree
from shapely.geometry import Point,box
from shapely.geometry.polygon import orient

from src.forest_comparison import load_tree_points
from src.satellite_tree_data import read_satellite
from src.satellite_tree_detection import DetectionSettings,learn_forest_color
from src.satellite_tree_precision import FEATURE_NAMES
from src.satellite_tree_recall import fit_recall_color
from src.satellite_tree_tuned2 import prepare_tuned2_trees
from src.satellite_tree_calibration import CalibrationReference
from tests.satellite_tree_fixtures import SatelliteTreeFixture
from tools.detect_tuned2_trees import main


class Tuned2PreparationTests(SatelliteTreeFixture,unittest.TestCase):
    def setUp(self):
        super().setUp()
        rgb,_,_,_,training,_,_=read_satellite(self.image,self.frame,self.bounds,self.forest,DetectionSettings())
        self.reference_model=learn_forest_color(rgb,training)
        sha=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
        self.recall_path=self.root/'recall.json'
        recall=dict(schema='godollo.satellite_tree_recall_model',version=1,map_sha256=sha(self.map_path),
                    forest_sha256=sha(self.forest_path),satellite_sha256=sha(self.image),
                    baseline_color_model=self.reference_model,
                    model=fit_recall_color(np.tile([110,105,75],(30,1)),np.full(30,.5),
                                           self.reference_model['minimum_greenness']),calibration={})
        self.recall_path.write_text(json.dumps(recall))
        self.precision_path=self.root/'precision.json'
        precision=dict(schema='godollo.satellite_tree_precision_model',version=1,map_sha256=sha(self.map_path),
                       forest_sha256=sha(self.forest_path),satellite_sha256=sha(self.image),
                       recall_profile_sha256=sha(self.recall_path),calibration={},
                       model=dict(feature_names=FEATURE_NAMES,feature_mean=[0.]*len(FEATURE_NAMES),
                                  feature_scale=[1.]*len(FEATURE_NAMES),coefficients=[0.]*(2*len(FEATURE_NAMES)),
                                  intercept=10.,minimum_score=.4,feature_expansion='standardized_linear_and_squares_clipped_8'))
        self.precision_path.write_text(json.dumps(precision))
        self.arguments=dict(config_path=self.config,map_path=self.map_path,training_forest_path=self.forest_path,
                            image_path=self.image,output_dir=self.output,recall_profile_path=self.recall_path,
                            precision_profile_path=self.precision_path,root=self.root)

    def alternate_exclusions(self):
        x,y=self.transform*(30.5,25.5)
        east,north=x-self.frame['origin'][0],y-self.frame['origin'][1]
        geometry=orient(box(east-15,north-15,east+15,north+15))
        document=json.loads(json.dumps(self.document))
        document['patches']=[{'id':'alternate','polygon':list(geometry.exterior.coords),'holes':[]}]
        path=self.root/'alternate.json';path.write_text(json.dumps(document))
        return path,document,geometry

    def test_cli_mask_is_independent_from_calibration_reference(self):
        path,document,geometry=self.alternate_exclusions()
        self.assertEqual(main(['--forest-exclusions',str(path),'--config',str(self.config),'--map',str(self.map_path),
                              '--colour-reference-forests',str(self.forest_path),'--image',str(self.image),
                              '--recall-profile',str(self.recall_path),'--precision-profile',str(self.precision_path),
                              '--output-dir',str(self.output)]),0)
        result=json.loads((self.output/'trees.instances.json').read_text())
        self.assertEqual(result['source']['color_model'],self.reference_model)
        self.assertNotEqual(result['source']['forest']['sha256'],result['source']['training_forest']['sha256'])
        points=load_tree_points(self.output/'trees.instances.json',document)
        self.assertTrue(any(self.forest.contains(Point(p)) for p in points))
        self.assertFalse(any(geometry.intersects(Point(p)) for p in points))
        self.assertFalse(cKDTree(points).query_pairs(12-1e-7))
        for instance in result['instances']:
            x,y=self.transform*(instance['source']['pixel_column']+.5,instance['source']['pixel_row']+.5)
            self.assertAlmostEqual(instance['matrix'][12],x-self.frame['origin'][0])
            self.assertAlmostEqual(instance['matrix'][14],-(y-self.frame['origin'][1]))

    def test_wrong_exclusion_frame_and_training_calibration_preserve_outputs(self):
        path,document,_=self.alternate_exclusions()
        prepare_tuned2_trees(path,**self.arguments)
        previous={p.name:p.read_bytes() for p in self.output.iterdir()}
        document['source']['map_sha256']='stale';path.write_text(json.dumps(document))
        with self.assertRaisesRegex(ValueError,'exclusion data does not match'):
            prepare_tuned2_trees(path,**self.arguments)
        self.assertEqual(previous,{p.name:p.read_bytes() for p in self.output.iterdir()})
        path,_,_=self.alternate_exclusions()
        profile=json.loads(self.precision_path.read_text())
        profile['forest_sha256']=hashlib.sha256(path.read_bytes()).hexdigest()
        self.precision_path.write_text(json.dumps(profile))
        with self.assertRaisesRegex(ValueError,'Precision profile does not match'):
            prepare_tuned2_trees(path,**self.arguments)
        self.assertEqual(previous,{p.name:p.read_bytes() for p in self.output.iterdir()})

    def test_rebuilt_basement_cut_omits_an_unsupported_satellite_candidate(self):
        import trimesh
        from clipped_terrain_fixture import carve_basement_terrain

        prepare_tuned2_trees(self.forest_path, **self.arguments)
        before = json.loads((self.output/'trees.instances.json').read_text())
        removed = before['instances'][0]
        east, _, south = removed['position']
        scene = trimesh.load_scene(self.map_path, process=False)
        carve_basement_terrain(scene, [box(east-1, -south-1, east+1, -south+1)])
        self.map_path.write_bytes(scene.export(file_type='glb'))
        exclusions = json.loads(self.forest_path.read_text())
        exclusions['source']['map_sha256'] = hashlib.sha256(self.map_path.read_bytes()).hexdigest()
        path = self.root/'clipped-map-exclusions.json'
        path.write_text(json.dumps(exclusions))
        prepare_tuned2_trees(path, reuse_calibration=True, **self.arguments)
        after = json.loads((self.output/'trees.instances.json').read_text())
        self.assertEqual(after['counts']['unsupported_ground_candidates'], 1)
        self.assertEqual({item['id'] for item in after['instances']},
                         {item['id'] for item in before['instances']} - {removed['id']})

    def test_publication_failure_restores_the_last_good_dataset(self):
        prepare_tuned2_trees(self.forest_path,**self.arguments)
        previous={p.name:p.read_bytes() for p in self.output.iterdir()}
        import os
        replace=os.replace
        def fail_report(source,target):
            if Path(target)==self.output/'report.json':raise OSError('simulated publication failure')
            return replace(source,target)
        with patch('src.satellite_tree_data.os.replace',side_effect=fail_report):
            with self.assertRaisesRegex(OSError,'simulated publication'):
                prepare_tuned2_trees(self.forest_path,**self.arguments)
        self.assertEqual(previous,{p.name:p.read_bytes() for p in self.output.iterdir()})

    def test_exclusions_argument_required_and_original_outputs_protected(self):
        with self.assertRaises(SystemExit) as error:
            main([])
        self.assertEqual(error.exception.code,2)
        with self.assertRaisesRegex(ValueError,'separate output'):
            prepare_tuned2_trees(self.forest_path,**{**self.arguments,'output_dir':self.map_path.parent})

    def test_rebuilt_map_reuses_calibration_only_with_exact_reference_and_image(self):
        prepare_tuned2_trees(self.forest_path, **self.arguments)
        before = json.loads((self.output/'trees.instances.json').read_text())
        from src.glb import read_glb, pack_glb
        document, binary = read_glb(self.map_path.read_bytes())
        document['scenes'][document.get('scene', 0)]['extras']['geometry_revision'] = 2
        self.map_path.write_bytes(pack_glb(document, binary))
        exclusions = json.loads(self.forest_path.read_text())
        exclusions['source']['map_sha256'] = hashlib.sha256(self.map_path.read_bytes()).hexdigest()
        path = self.root/'rebuilt-map-exclusions.json'
        path.write_text(json.dumps(exclusions))
        with self.assertRaisesRegex(ValueError, 'training data does not match'):
            prepare_tuned2_trees(path, **self.arguments)
        prepare_tuned2_trees(path, reuse_calibration=True, **self.arguments)
        after = json.loads((self.output/'trees.instances.json').read_text())
        self.assertEqual(after['instances'], before['instances'])
        self.assertEqual(after['map']['map_sha256'], exclusions['source']['map_sha256'])
        self.assertEqual(after['source']['calibration_map_sha256'], before['map']['map_sha256'])
        self.assertEqual(after['source']['precision_model'], before['source']['precision_model'])
        reference = json.loads(self.forest_path.read_text())
        reference['description'] = 'a different calibration reference'
        self.forest_path.write_text(json.dumps(reference))
        with self.assertRaisesRegex(ValueError, 'Recall profile does not match'):
            prepare_tuned2_trees(path, reuse_calibration=True, **self.arguments)

    def test_transfer_keeps_reference_validation_and_uses_target_geography(self):
        import rasterio
        from rasterio.transform import from_bounds
        from pyproj import Transformer
        from shapely.affinity import translate
        from tests.test_tree_map import TreeMapTests
        from src.config import coordinate_frame

        fixture = TreeMapTests()
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        ox,oy = self.frame['origin']
        x0,y0,x1,y1 = self.frame['bounds']
        absolute = [ox+x0+5000,oy+y0,ox+x1+5000,oy+y1]
        inverse = Transformer.from_crs(self.frame['crs'],'EPSG:4326',always_xy=True)
        points = [inverse.transform(x,y) for x in absolute[::2] for y in absolute[1::2]]
        fixture.config['bbox'] = [min(p[0] for p in points)-1e-6,min(p[1] for p in points)-1e-6,
                                  max(p[0] for p in points)+1e-6,max(p[1] for p in points)+1e-6]
        fixture.config['projected_bounds_m'] = absolute
        fixture.frame = coordinate_frame(fixture.config)
        fixture.write_map()
        target_config = fixture.root/'config.json'
        target_config.write_text(json.dumps(fixture.config))
        bounds = fixture.frame['bounds']
        origin = fixture.frame['origin']
        with rasterio.open(self.image) as source:
            pixels,profile = source.read(), source.profile
        profile['transform'] = from_bounds(bounds[0]+origin[0],bounds[1]+origin[1],
                                           bounds[2]+origin[0],bounds[3]+origin[1],40,50)
        target_image = fixture.root/'sentinel.tif'
        with rasterio.open(target_image,'w',**profile) as dst:
            dst.write(pixels)
        target_forest = json.loads(json.dumps(self.document))
        target_forest['coordinate_frame'].update(origin_projected_m=list(origin),bounds_m=list(bounds))
        target_forest['source']['map_sha256'] = hashlib.sha256(fixture.path.read_bytes()).hexdigest()
        geometry = translate(self.forest,bounds[0]-self.bounds[0],bounds[1]-self.bounds[1])
        target_forest['patches'][0].update(polygon=list(geometry.exterior.coords),
                                          holes=[list(r.coords) for r in geometry.interiors])
        exclusions = fixture.root/'forest.json'
        exclusions.write_text(json.dumps(target_forest))
        arguments = {**self.arguments,'config_path':target_config,'map_path':fixture.path,
                     'image_path':target_image,'asset_path':self.asset,
                     'reference':CalibrationReference(self.config,self.map_path,self.image)}
        prepare_tuned2_trees(exclusions,**arguments)
        document = json.loads((self.output/'trees.instances.json').read_text())
        self.assertGreater(len(document['instances']),0)
        self.assertEqual(document['source']['color_model'],self.reference_model)
        self.assertEqual(document['map']['map_sha256'],target_forest['source']['map_sha256'])
        self.assertEqual(document['source']['forest'], {
            'path': 'forest.json', 'relative_to': 'map_directory',
            'sha256': hashlib.sha256(exclusions.read_bytes()).hexdigest()})
        self.assertEqual(document['source']['reference_calibration']['image_sha256'],
                         hashlib.sha256(self.image.read_bytes()).hexdigest())
        self.assertNotEqual(document['source']['satellite']['sha256'],
                            document['source']['reference_calibration']['image_sha256'])
        for item in document['instances']:
            x,y = profile['transform']*(item['source']['pixel_column']+.5,item['source']['pixel_row']+.5)
            self.assertAlmostEqual(item['position'][0],x-origin[0])
            self.assertAlmostEqual(item['position'][2],-(y-origin[1]))
        # A clipped opening in a runtime forest must not fill back up with
        # satellite trees. Clearance is in local east/north, not runtime X/Z.
        first = document['instances'][0]
        x, _, z = first['position']
        prepare_tuned2_trees(exclusions, clearance=Point(x, -z).buffer(.25), **arguments)
        cleared = json.loads((self.output/'trees.instances.json').read_text())
        self.assertEqual(cleared['counts']['cleared_candidates'], 1)
        self.assertEqual(cleared['instances'], document['instances'][1:])
        previous = (self.output/'trees.instances.json').read_bytes()
        with rasterio.open(self.image,'r+') as source:
            pixels = source.read();pixels[:,0,0] = 0;source.write(pixels)
        with self.assertRaisesRegex(ValueError,'Recall profile does not match'):
            prepare_tuned2_trees(exclusions,**arguments)
        self.assertEqual(previous,(self.output/'trees.instances.json').read_bytes())


if __name__=='__main__':
    unittest.main()
